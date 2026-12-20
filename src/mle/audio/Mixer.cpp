#include "Mixer.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <ranges>

#include "mle/core/Assert.h"

namespace mle::audio {
namespace {
constexpr f32 MIN_FADE_MS = 10.0F;
constexpr f32 MIN_FADE = toFrames(MIN_FADE_MS);
constexpr f32 MAX_GAIN = 8.0F;  // 18 dB
constexpr u32 METER_BLOCKS = 32;

/// Something that is no number becomes 0. In a filter it would stay for ever.
f32 clean(f32 value, f32 max) {
    return value > 0.0F ? std::min(value, max) : 0.0F;
}

f32 atLeast(f32 min, f32 value) {
    return value > min ? value : min;
}

/// Adds sound to one side of a bus while its gain goes from one value to another.
void add(const f32* in, f32* out, u32 frames, f32 from, f32 to) {
    const f32 step = (to - from) / as<f32>(frames);
    for (u32 i = 0; i < frames; ++i) {
        out[i] += in[i] * (from + (step * as<f32>(i)));
    }
}
}  // namespace

Mixer::Mixer() :
    generations_(MAX_VOICES, 1),
    voices_(MAX_VOICES) {
    for (u32 slot = MAX_VOICES; slot > 0; --slot) {
        free_slots_.push_back(slot - 1);
    }
    playing_.reserve(MAX_VOICES);
    sortBuses();
}

VoiceId Mixer::start(VoiceCI ci) {
    MLE_CHECK((ci.sound != nullptr) != (ci.stream != nullptr), "a voice needs a sound or a stream");
    if (ci.sound != nullptr) {
        const auto& [info, samples] = *ci.sound;
        MLE_CHECK(info.channels > 0 && info.channels <= SoundInfo::MAX_CHANNELS && info.channels % info.stemCount() == 0,
                  "a sound with {} channels in {} stem(s)", info.channels, info.stemCount());
        MLE_CHECK(samples.size() >= info.frames * info.channels, "{} samples for {} frames of {} channels", samples.size(), info.frames, info.channels);
        MLE_CHECK(!ci.loop || (info.loop_start < info.loop_end && info.loop_end <= info.frames), "a loop from frame {} to {}, but there are {} frames",
                  info.loop_start, info.loop_end, info.frames);
    }
    MLE_CHECK(ci.bus < MAX_BUSES && ci.duck.bus < MAX_BUSES, "buses {} and {}, but there are only {}", ci.bus, ci.duck.bus, MAX_BUSES);
    // While a sound card is opened no voice ends, and a fight soon has them all. Music without a place would be lost for good.
    constexpr usize ONLY_FOR_STREAMS = 8;
    if (free_slots_.size() <= (ci.stream ? 0 : ONLY_FOR_STREAMS)) {
        return {};
    }
    const u32 slot = free_slots_.back();
    free_slots_.pop_back();
    voices_[slot].position.store(ci.stream ? ci.stream->start() : ci.start, std::memory_order_relaxed);
    voices_[slot].ci = std::move(ci);
    send({.type = Command::Type::START, .target = as<u16>(slot)});
    return {.slot = slot, .generation = generations_[slot]};
}

void Mixer::stop(VoiceId id, f32 fade_ms) {
    if (isPlaying(id)) {
        send({.type = Command::Type::STOP, .target = as<u16>(id.slot), .ms = fade_ms});
    }
}

void Mixer::setGain(VoiceId id, vec2f gain, f32 ms) {
    if (isPlaying(id)) {
        send({.type = Command::Type::GAIN, .target = as<u16>(id.slot), .ms = ms, .values = {gain.x, gain.y}});
    }
}

void Mixer::setPitch(VoiceId id, f32 pitch, f32 ms) {
    if (isPlaying(id)) {
        send({.type = Command::Type::PITCH, .target = as<u16>(id.slot), .ms = ms, .values = {pitch}});
    }
}

void Mixer::setStems(VoiceId id, std::span<const f32> gains, f32 ms) {
    if (isPlaying(id)) {
        Command command{.type = Command::Type::STEMS, .target = as<u16>(id.slot), .ms = ms};
        std::ranges::copy(gains.first(std::min(gains.size(), command.values.size())), command.values.begin());
        send(command);
    }
}

void Mixer::setParents(std::span<const BusId> parents) {
    MLE_CHECK(parents.size() <= MAX_BUSES, "{} buses, but only {} are possible", parents.size(), MAX_BUSES);
    for (usize bus = 1; bus < parents.size(); ++bus) {
        usize steps = 0;
        for (usize up = bus; up != MASTER; up = parents[up]) {
            MLE_CHECK(parents[up] < parents.size() && ++steps < parents.size(), "bus {} does not lead to the master", bus);
        }
        send({.type = Command::Type::PARENT, .target = as<u16>(bus), .parent = parents[bus]});
    }
}

void Mixer::setBus(BusId bus, const BusCI& ci, f32 ms) {
    MLE_CHECK(bus < MAX_BUSES, "bus {}, but there are only {}", bus, MAX_BUSES);
    send({.type = Command::Type::BUS, .target = bus, .paused = ci.paused, .ms = ms, .values = {ci.gain, ci.lowpass_hz}});
}

void Mixer::setCeiling(f32 ceiling) {
    send({.type = Command::Type::CEILING, .values = {ceiling}});
}

Meter Mixer::meter(BusId bus) const {
    MLE_CHECK(bus < MAX_BUSES, "bus {}, but there are only {}", bus, MAX_BUSES);
    return buses_[bus].meter.load(std::memory_order_relaxed);
}

void Mixer::retire(std::unique_ptr<const Sound> sound) {
    if (sound && isUsed(sound.get())) {
        retired_.push_back(std::move(sound));
    }
}

bool Mixer::isUsed(const Sound* sound) const {
    return std::ranges::any_of(voices_, [sound](const Voice& v) { return v.ci.sound == sound; });
}

void Mixer::update() {
    usize sent = 0;
    while (sent < pending_.size() && commands_.push(pending_[sent])) {
        ++sent;
    }
    pending_.erase(pending_.begin(), pending_.begin() + as<isize>(sent));
    released_.fetch_add(sent, std::memory_order_release);

    while (const auto slot = ended_.pop()) {
        ++generations_[*slot];
        voices_[*slot].ci = {};
        free_slots_.push_back(*slot);
    }
    std::erase_if(retired_, [this](const auto& sound) { return !isUsed(sound.get()); });
}

void Mixer::render(std::span<f32> out) {
    for (usize i = 0; i + 1 < out.size(); i += 2) {
        if (ready_at_ == BLOCK) {
            mixBlock();
            ready_at_ = 0;
        }
        out[i] = ready_[0][ready_at_];
        out[i + 1] = ready_[1][ready_at_];
        ++ready_at_;
    }
}

void Mixer::mixBlock() {
    runCommands();
    for (u32 at = 0; at < BLOCK;) {
        const u32 end = startVoices(at);
        for (const u32 slot : playing_) {
            auto& v = voices_[slot];
            if (v.state == Voice::State::PLAYING || v.state == Voice::State::STOPPING) {
                mixVoice(v, at, end);
            }
        }
        at = end;
    }
    std::erase_if(playing_, [this](u32 slot) { return voices_[slot].state == Voice::State::FREE; });
    mixBuses();
    if (++blocks_ % METER_BLOCKS == 0) {
        measure();
    }
}

void Mixer::runCommands() {
    const u64 released = released_.load(std::memory_order_acquire);
    for (; taken_ != released; ++taken_) {
        if (const auto command = commands_.pop()) {
            runCommand(*command);
        }
    }
}

void Mixer::runCommand(const Command& command) {
    switch (command.type) {
        case Command::Type::PARENT:
            buses_[command.target].parent = command.parent;
            sortBuses();
            break;
        case Command::Type::BUS: {
            auto& bus = buses_[command.target];
            const f32 ms = atLeast(MIN_FADE_MS, command.ms);
            bus.gain.go(clean(command.values[0], command.target == MASTER ? 1.0F : MAX_GAIN), ms);
            bus.low_pass.go(clean(command.values[1], LowPass::OFF_HZ), ms);
            if (blocks_ == 0) {  // Nobody has heard anything yet. Somebody who has turned everything off shall not hear the first moment.
                bus.gain.set(bus.gain.target());
            }
            bus.paused = command.paused;
            sortBuses();
            break;
        }
        case Command::Type::CEILING:
            limiter_.setCeiling(clean(command.values[0], 1.0F));
            break;
        case Command::Type::START:
            beginVoice(command.target);
            break;
        default:
            runVoiceCommand(command);
    }
}

void Mixer::beginVoice(u32 slot) {
    auto& v = voices_[slot];
    v.state = Voice::State::WAITING;
    v.generation = generations_[slot];
    v.time = as<f64>(v.position.load(std::memory_order_relaxed));
    v.due = -1.0;
    v.take_over = v.ci.take_over;
    if (auto* old = find(v.take_over.from); old != nullptr && old->state == Voice::State::WAITING) {
        v.take_over.from = old->take_over.from;
        v.take_over.bar_ms = old->take_over.bar_ms;
        endVoice(*old);
    }
    v.hold = MIN_FADE;
    const f32 fade_ms = v.time > 0.0 ? atLeast(MIN_FADE_MS, v.ci.fade_ms) : v.ci.fade_ms;
    v.fade.set(fade_ms > 0.0F ? 0.0F : 1.0F);
    v.fade.go(1.0F, fade_ms);
    v.left.set(clean(v.ci.gain.x, MAX_GAIN));
    v.right.set(clean(v.ci.gain.y, MAX_GAIN));
    v.pitch.set(clean(v.ci.pitch, MAX_SPEED));
    for (usize i = 0; i < v.stems.size(); ++i) {
        v.stems[i] = Ramp{clean(v.ci.stems[i], MAX_GAIN), Ramp::Shape::POWER};
    }
    playing_.push_back(slot);
}

void Mixer::runVoiceCommand(const Command& command) {
    auto& v = voices_[command.target];
    if (v.state == Voice::State::FREE) {
        return;  // It has ended, and the other thread does not know yet.
    }
    const auto change = [&](Ramp& ramp, usize value, f32 max) {
        if (v.state == Voice::State::WAITING) {
            ramp.set(clean(command.values[value], max));
        } else {
            ramp.go(clean(command.values[value], max), atLeast(MIN_FADE_MS, command.ms));
        }
    };
    switch (command.type) {
        case Command::Type::STOP:
            stopVoice(v, command.ms);
            break;
        case Command::Type::PITCH:
            change(v.pitch, 0, MAX_SPEED);
            break;
        case Command::Type::GAIN:
            change(v.left, 0, MAX_GAIN);
            change(v.right, 1, MAX_GAIN);
            break;
        case Command::Type::STEMS:
            for (usize i = 0; i < v.stems.size(); ++i) {
                change(v.stems[i], i, MAX_GAIN);
            }
            break;
        default:
            break;
    }
}

void Mixer::sortBuses() {
    std::array<u32, MAX_BUSES> depth{};
    for (usize i = 0; i < MAX_BUSES; ++i) {
        order_[i] = as<BusId>(i);
        // While the tree is changed bus by bus there can be a circle for a moment.
        for (BusId bus = order_[i]; bus != MASTER && depth[i] < MAX_BUSES; bus = buses_[bus].parent) {
            ++depth[i];
        }
    }
    std::ranges::sort(order_, {}, [&](BusId bus) { return depth[bus]; });
    for (const BusId id : order_) {
        auto& bus = buses_[id];
        bus.held = bus.paused || (id != MASTER && buses_[bus.parent].held);
    }
}

f64 Mixer::seconds(VoiceId id) const {
    if (!isPlaying(id)) {
        return 0.0;
    }
    const VoiceCI& ci = voices_[id.slot].ci;
    const SoundInfo* const info = ci.stream ? ci.stream->info() : &ci.sound->info;
    return info != nullptr ? as<f64>(position(id)) / info->rate : 0.0;
}

Mixer::Voice* Mixer::find(VoiceId id) {
    auto& v = voices_[id.slot];
    return id.generation != 0 && v.generation == id.generation && v.state != Voice::State::FREE ? &v : nullptr;
}

f64 Mixer::Voice::speed() const {
    constexpr f64 MIN_SPEED = 0.01;
    return std::clamp(as<f64>(pitch.value()) * info->rate / MIX_RATE, MIN_SPEED, as<f64>(MAX_SPEED));
}

bool Mixer::canPlay(const Voice& v) const {
    if (buses_[v.ci.bus].held) {
        return false;
    }
    const auto* stream = v.ci.stream.get();
    if (stream == nullptr || stream->complete()) {
        return true;
    }
    // There always has to be enough left to fade out at the highest speed. After a gap it waits for more, so that the next one is not too close.
    constexpr f64 TO_GO_ON = (MIN_FADE + BLOCK) * MAX_SPEED + Resampler::TAPS;
    const bool silent = v.state == Voice::State::WAITING || v.hold == 0.0F;
    return stream->info() != nullptr && as<f64>(stream->end()) - v.time >= (silent ? 2.0 : 1.0) * TO_GO_ON;
}

f64 Mixer::dueTime(const Voice& old, const TakeOver& how) {
    if (how.sync == MusicSync::NOW) {
        return old.time;
    }
    const auto& info = *old.info;
    f64 at = old.time;
    f64 due = as<f64>(info.frames);
    if (old.loops()) {
        due = as<f64>(info.loop_end);
        at = at < due ? at : as<f64>(info.loop_start) + std::fmod(at - due, due - as<f64>(info.loop_start));
    }
    const f64 bar = how.bar_ms * info.rate / 1'000.0;
    if (how.sync == MusicSync::BAR && bar >= 1.0) {
        // These numbers are not exact. A bar that starts less than half a frame ago starts now.
        due = std::min(due, std::round(std::ceil((at - 0.5) / bar) * bar));
    }
    return old.time + (due - at);
}

u32 Mixer::startVoices(u32 at) {
    u32 next = BLOCK;
    for (const u32 slot : playing_) {
        auto& v = voices_[slot];
        if (v.state != Voice::State::WAITING) {
            continue;
        }
        if (v.ci.stream && v.ci.stream->failed()) {
            stopVoice(v, v.take_over.fade_ms);
            continue;
        }
        if (!canPlay(v)) {
            v.due = -1.0;  // When it is ready it needs a new moment.
            continue;
        }
        auto* old = find(v.take_over.from);
        // One that stands still would never get there.
        if (old != nullptr && old->state == Voice::State::PLAYING && canPlay(*old)) {
            if (v.due < 0.0) {
                v.due = dueTime(*old, v.take_over);
            }
            const f64 wait = std::round((v.due - old->time) / old->speed());
            if (wait > 0.0) {
                next = as<u32>(std::min(as<f64>(next), at + wait));
                continue;
            }
        }
        if (old != nullptr && old->state == Voice::State::PLAYING) {
            stopVoice(*old, v.take_over.fade_ms);
        }
        v.info = v.ci.stream ? v.ci.stream->info() : &v.ci.sound->info;
        v.state = Voice::State::PLAYING;
    }
    return next;
}

void Mixer::stopVoice(Voice& v, f32 fade_ms) {
    const bool waits = v.state == Voice::State::WAITING;
    if (auto* old = waits ? find(v.take_over.from) : nullptr; old != nullptr) {
        stopVoice(*old, fade_ms);
    }
    if (waits || v.hold == 0.0F) {  // It is silent, and when its bus goes on it must not come back only to fade.
        endVoice(v);
        return;
    }
    v.state = Voice::State::STOPPING;
    v.fade.go(0.0F, atLeast(MIN_FADE_MS, fade_ms));
}

void Mixer::endVoice(Voice& v) {
    v.state = Voice::State::FREE;
    (void)ended_.push(as<u32>(&v - voices_.data()));  // There is a place for every voice.
}

void Mixer::fetch(const Voice& v, i64 time, u32 count) {
    const auto& info = *v.info;
    const auto* stream = v.ci.stream.get();
    for (u32 done = 0; done < count;) {
        // As much as is in one piece. Nothing before the start and after the end.
        std::span<const i16> samples;
        const i64 at = time + done;
        if (stream != nullptr) {
            if (at >= as<i64>(stream->start()) && at < as<i64>(stream->end())) {
                samples = stream->samples(as<u64>(at));
            }
        } else if (at >= 0) {
            const u64 frame = v.ci.loop ? info.loopedFrame(as<u64>(at)) : as<u64>(at);
            const u64 end = v.ci.loop ? info.loop_end : info.frames;
            if (frame < end) {
                samples = std::span{v.ci.sound->samples}.subspan(frame * info.channels, (end - frame) * info.channels);
            }
        }
        const u32 frames = as<u32>(std::clamp<usize>(samples.size() / info.channels, 1, count - done));
        for (u32 channel = 0; channel < info.channels; ++channel) {
            f32* out = &source_[channel][done];
            for (u32 i = 0; i < frames; ++i) {
                constexpr f32 SCALE = 1.0F / 32768.0F;
                out[i] = samples.empty() ? 0.0F : as<f32>(samples[(i * info.channels) + channel]) * SCALE;
            }
        }
        done += frames;
    }
}

void Mixer::mixVoice(Voice& v, u32 begin, u32 end) {
    const u32 frames = end - begin;
    const f32 hold_before = v.hold;
    v.hold = std::clamp(v.hold + (canPlay(v) ? as<f32>(frames) : -as<f32>(frames)), 0.0F, MIN_FADE);
    if (hold_before == 0.0F && v.hold == 0.0F) {
        if (v.state == Voice::State::STOPPING) {
            endVoice(v);
        }
        return;
    }

    const vec2f gain_before = v.fade.value() * hold_before / MIN_FADE * vec2f{v.left.value(), v.right.value()};
    const vec2f gain_after = v.fade.advance(frames) * v.hold / MIN_FADE * vec2f{v.left.advance(frames), v.right.advance(frames)};
    v.pitch.advance(frames);
    const f64 speed = v.speed();
    const f64 first = std::floor(v.time);
    const bool exact = speed == 1.0 && first == v.time;

    const u32 channels = v.info->channels / v.info->stemCount();
    bool audible = false;
    for (u32 stem = 0; stem < v.info->stemCount(); ++stem) {
        const vec2f from = gain_before * v.stems[stem].value();
        const vec2f to = gain_after * v.stems[stem].advance(frames);
        if (from == vec2f{0.0F} && to == vec2f{0.0F}) {
            continue;
        }
        if (!audible && exact) {
            fetch(v, as<i64>(first), frames);
        } else if (!audible) {
            resampler_.aim(v.time - first, speed, frames);
            fetch(v, as<i64>(first) - Resampler::BEFORE, as<u32>(v.time - first + (speed * (frames - 1))) + Resampler::TAPS);
        }
        audible = true;
        const f32* samples = nullptr;
        for (u32 side = 0; side < 2; ++side) {
            if (side < channels) {  // One channel goes to both sides.
                samples = source_[(stem * channels) + side].data();
                if (!exact) {
                    resampler_.read(samples, resampled_.data());
                    samples = resampled_.data();
                }
            }
            add(samples, &buses_[v.ci.bus].block[side][begin], frames, from[as<int>(side)], to[as<int>(side)]);
        }
    }
    if (audible) {
        buses_[v.ci.bus].used = true;
        auto& ducked = buses_[v.ci.duck.bus];
        const f32 gain = clean(v.ci.duck.gain, 1.0F);
        if (v.state == Voice::State::PLAYING && gain < ducked.duck_to) {
            ducked.duck_to = gain;
            ducked.duck_down = (1.0F - gain) * BLOCK / toFrames(atLeast(MIN_FADE_MS, v.ci.duck.attack_ms));
            ducked.duck_up = (1.0F - gain) * BLOCK / toFrames(atLeast(MIN_FADE_MS, v.ci.duck.release_ms));
        }
    }

    v.time += speed * frames;
    const u64 time = as<u64>(v.time);
    v.position.store(v.loops() ? v.info->loopedFrame(time) : std::min(time, v.info->frames), std::memory_order_relaxed);
    if (v.ci.stream) {
        v.ci.stream->release(std::max<u64>(time, v.ci.stream->start() + Resampler::BEFORE) - Resampler::BEFORE);
    }
    if ((v.state == Voice::State::STOPPING && v.fade.framesLeft() == 0.0F) || (!v.loops() && time >= v.info->frames)) {
        endVoice(v);
    }
}

void Mixer::mixBuses() {
    buses_[MASTER].used = true;  // The limiter always has a block to give.
    for (const BusId id : std::views::reverse(order_)) {
        auto& bus = buses_[id];
        bus.used = bus.used || !bus.low_pass.silent();
        bus.low_pass.process(bus.block);
        if (id == MASTER) {
            limiter_.process(bus.block);
        }
        const f32 before = bus.gain.value() * bus.duck;
        bus.duck = bus.duck > bus.duck_to ? std::max(bus.duck_to, bus.duck - bus.duck_down) : std::min(bus.duck_to, bus.duck + bus.duck_up);
        bus.duck_to = 1.0F;
        const f32 step = ((bus.gain.advance(BLOCK) * bus.duck) - before) / as<f32>(BLOCK);
        for (auto& side : bus.block) {
            for (u32 i = 0; i < BLOCK && bus.used; ++i) {
                side[i] *= before + (step * as<f32>(i));
            }
        }
        if (id == MASTER) {
            ready_ = bus.block;
        } else if (bus.used) {
            auto& parent = buses_[bus.parent];
            parent.used = true;
            for (usize side = 0; side < 2; ++side) {
                add(bus.block[side].data(), parent.block[side].data(), BLOCK, 1.0F, 1.0F);
            }
        }
        if (bus.used) {
            for (const auto& side : bus.block) {
                for (const f32 sample : side) {
                    bus.peak = std::max(bus.peak, std::abs(sample));
                    bus.square_sum += sample * sample;
                }
            }
            bus.block = {};
            bus.used = false;
        }
    }
}

void Mixer::measure() {
    for (auto& bus : buses_) {
        bus.meter.store({.peak = bus.peak, .rms = std::sqrt(bus.square_sum / (2 * BLOCK * METER_BLOCKS))}, std::memory_order_relaxed);
        bus.peak = 0.0F;
        bus.square_sum = 0.0F;
    }
}
}  // namespace mle::audio
