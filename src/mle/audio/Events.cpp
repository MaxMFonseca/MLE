#include "Events.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <span>
#include <tuple>
#include <utility>

#include "mle/core/Threads.h"
#include "mle/utils/RNG.h"

namespace mle::audio {
namespace {
constexpr f32 INAUDIBLE = 0.0005F;  // -66 dB
constexpr f32 STEAL_FADE_MS = 30.0F;
constexpr f32 LOOP_FADE_MS = 100.0F;
constexpr f64 LATE_MS = 300.0;
}  // namespace

f32 Events::Voice::speed() const {
    return std::lerp(event->def.pitch.min, event->def.pitch.max, random.y) * pitch;
}

/// Those with a higher rank stay. When two are equal, the new one does.
auto Events::Voice::rankInEvent() const {
    const auto steal = event->def.limit.steal;
    const f64 age = steal == Steal::NONE ? -as<f64>(id) : as<f64>(id);
    return std::tuple{event, steal == Steal::QUIETEST ? as<f64>(loudness) : age, id};
}

auto Events::Voice::rankInBus(const Buses& buses) const {
    return std::tuple{buses[bus].is_protected, event->def.priority, loudness, id};
}

void Events::setTable(const Named<EventDef>& defs) {
    for (auto& [_, event] : events_) {
        event.known = false;
        event.reported = false;
        event.variants.clear();
    }
    for (const auto& [name, def] : defs) {
        auto& event = events_[EventName{name}.hash()];
        event.name = name;
        event.def = def;
        event.known = true;
        event.bus = buses_.find(def.bus);
        event.duck = {};
        if (def.duck) {
            event.duck = {.bus = buses_.find(def.duck->bus),
                          .gain = decibelToGain(def.duck->gain_db),
                          .attack_ms = def.duck->attack_ms,
                          .release_ms = def.duck->release_ms};
        }
        event.next = 0;
        for (const auto& file : def.variants) {
            event.variants.push_back(&sounds_.get(file.text));
        }
    }
}

Events::Event& Events::find(EventName name) {
    MLE_ASSERT_THREAD(MAIN);
    auto& event = events_[name.hash()];
    if (!event.known && !std::exchange(event.reported, true)) {
        event.name = name.text();
        std::vector<std::string> names;
        for (const auto& [_, other] : events_) {
            if (other.known) {
                names.push_back(other.name);
            }
        }
        report_.unknown("event", name.text(), names);
    }
    return event;
}

Events::Voice* Events::find(u64 id) {
    MLE_ASSERT_THREAD(MAIN);
    const auto it = std::ranges::lower_bound(voices_, id, {}, &Voice::id);
    return it != voices_.end() && it->id == id ? &*it : nullptr;
}

void Events::stopOneShots() {
    MLE_ASSERT_THREAD(MAIN);
    std::erase_if(hits_, [this](const Hit& hit) { return !buses_[hit.event->bus].is_protected; });
    std::erase_if(voices_, [this](const Voice& v) {
        const bool ends = !v.loop && !buses_[v.bus].is_protected;
        if (ends) {
            mixer_.stop(v.voice);
        }
        return ends;
    });
}

u64 Events::start(EventName name, const PlayCI& ci) {
    auto& rng = ThreadRNG::i();
    voices_.push_back({.id = ++last_id_, .event = &find(name), .ci = ci, .loop = true, .random = {rng.rngf(), rng.rngf()}});
    return last_id_;
}

void Events::stop(u64 id) {
    if (auto* v = find(id); v != nullptr) {
        mixer_.stop(v->voice, LOOP_FADE_MS);
        voices_.erase(voices_.begin() + (v - voices_.data()));
    }
}

void Events::setPos(u64 id, vec2f pos) {
    if (auto* v = find(id); v != nullptr) {
        v->ci.pos = pos;
    }
}

void Events::setGain(u64 id, f32 gain) {
    if (auto* v = find(id); v != nullptr) {
        v->ci.intensity = gain;
    }
}

void Events::setPitch(u64 id, f32 pitch) {
    constexpr f32 MIN_PITCH = 0.01F;
    constexpr f32 MAX_PITCH = 8.0F;
    if (auto* v = find(id); v != nullptr) {
        v->pitch = pitch > MIN_PITCH ? std::min(pitch, MAX_PITCH) : MIN_PITCH;  // Also when it is no number
    }
}

void Events::update(f32 dt, const Listener& listener) {
    const f32 ms = dt * 1'000.0F;
    time_ms_ += ms;
    listener_ = listener;
    std::erase_if(voices_, [this](const Voice& v) { return !v.loop && !mixer_.isPlaying(v.voice); });
    for (const auto& hit : hits_) {
        if (const auto result = add(hit); result != PlayResult::PLAYED) {
            ++hit.event->counts[as<usize>(result)];
        }
    }
    hits_.clear();
    choose();
    for (auto& v : voices_) {
        apply(v, ms);
    }
    std::erase_if(voices_, [](const Voice& v) { return !v.loop && !v.playing(); });
}

PlayResult Events::add(const Hit& hit) {
    auto& event = *hit.event;
    if (std::ranges::none_of(event.variants, &Sounds::Entry::sound)) {
        return PlayResult::NO_SOUND;
    }
    if (buses_[event.bus].paused) {
        return PlayResult::PAUSED;
    }
    auto& rng = ThreadRNG::i();
    Voice v{.id = last_id_ + 1, .event = &event, .ci = hit.ci, .random = {rng.rngf(), rng.rngf()}};
    place(v);
    if (!(v.loudness > INAUDIBLE)) {
        return PlayResult::TOO_QUIET;
    }

    const auto& coalesce = event.def.coalesce;
    const f64 window_ms = coalesce ? coalesce->window_ms : 0.0;
    const f64 cooldown_ms = event.def.limit.cooldown_ms;
    std::erase_if(event.groups, [&](const Group& group) { return time_ms_ - group.start_ms >= std::max(window_ms, cooldown_ms); });
    auto group = std::ranges::find(event.groups, hit.ci.key, &Group::key);
    if (group != event.groups.end()) {
        const f64 age_ms = time_ms_ - group->start_ms;
        // Somebody who is hit after an enemy far away was, has to hear that from the beginning.
        constexpr f32 MUCH_LOUDER = 2.0F;
        auto* voice = find(group->voice);
        const bool stands_out = voice != nullptr && voice->playing() && v.loudness > MUCH_LOUDER * group->loudest;
        if (coalesce && age_ms < window_ms && voice != nullptr && (!stands_out || age_ms < cooldown_ms)) {
            join(*group, *voice, v, coalesce);
            return PlayResult::JOINED;
        }
        if (age_ms < cooldown_ms) {
            // The order of the calls must not decide who is heard. But a sound that has played for a while does not move to somebody else.
            constexpr f64 ONE_MOMENT_MS = 80.0;
            if (voice != nullptr && age_ms < ONE_MOMENT_MS) {
                join(*group, *voice, v, {});
            }
            return PlayResult::COOLDOWN;
        }
        event.groups.erase(group);
    }
    if (window_ms > 0.0 || cooldown_ms > 0.0) {
        event.groups.push_back({.key = hit.ci.key, .start_ms = time_ms_, .voice = v.id, .loudest = v.loudness, .total = v.loudness});
    }
    voices_.push_back(v);
    last_id_ = v.id;
    return PlayResult::PLAYED;
}

void Events::join(Group& group, Voice& voice, const Voice& hit, const std::optional<EventDef::Coalesce>& how) {
    group.total += hit.loudness;
    if (hit.loudness > group.loudest) {
        group.loudest = hit.loudness;
        voice.ci = hit.ci;
        voice.random.x = hit.random.x;
    }
    if (how) {
        voice.boost = std::min(how->max_gain, 1.0F + (how->gain_per_doubling * std::log2(group.total / group.loudest)));
    }
}

f32 Events::level(const Voice& v) const {
    if (v.playing()) {
        return v.file->level(v.loop ? 0 : mixer_.position(v.voice));
    }
    f32 ret = 0.0F;
    for (const auto* file : v.event->variants) {
        ret = std::max(ret, file->level(0));
    }
    return ret;
}

void Events::place(Voice& v) const {
    const auto& def = v.event->def;
    if (!v.playing()) {
        v.bus = v.event->bus;
    }
    f32 gain = v.event->known ? std::lerp(def.volume.min, def.volume.max, v.random.x) * v.ci.intensity * v.boost : 0.0F;
    v.gain = vec2f{gain};
    if (def.spatial && v.ci.pos) {
        const auto& [near, far, pan] = *def.spatial;
        const vec2f offset = *v.ci.pos - listener_.focus;
        const f32 closeness = std::clamp((far - glm::length(offset)) / (far - near), 0.0F, 1.0F);
        gain *= closeness * closeness;
        // The place on the screen decides about left and right. In the middle one step to the side is only a little.
        const f32 side = glm::dot(offset, vec2f{std::cos(listener_.yaw), -std::sin(listener_.yaw)});
        constexpr f32 SMALLEST_MIDDLE = 0.1F;
        const f32 angle = (1.0F + (pan * side / std::hypot(side, std::max(near, SMALLEST_MIDDLE * far)))) * std::numbers::pi_v<f32> / 4.0F;
        v.gain = gain * std::numbers::sqrt2_v<f32> * vec2f{std::cos(angle), std::sin(angle)};  // Equally loud everywhere
    }
    v.loudness = gain * buses_[v.bus].gain * level(v);
}

void Events::choose() {
    candidates_.clear();
    for (auto& v : voices_) {
        if (v.loop && v.playing() && (v.sound != v.file->sound() || v.bus != v.event->bus || !std::ranges::contains(v.event->variants, v.file))) {
            stopVoice(v, LOOP_FADE_MS);  // Something was loaded again. The new one goes on at the same place.
        }
        place(v);
        v.result = v.loudness > INAUDIBLE ? PlayResult::PLAYED : PlayResult::TOO_QUIET;
        if (v.result == PlayResult::PLAYED && !buses_[v.bus].paused) {
            constexpr f32 KEEP = 1.1F;  // Otherwise two loops that are equally loud take turns.
            v.loudness *= v.loop && v.playing() ? KEEP : 1.0F;
            candidates_.push_back(&v);
        }
    }

    std::ranges::sort(candidates_, std::ranges::greater{}, [](const Voice* v) { return v->rankInEvent(); });
    const Event* event = nullptr;
    u32 count = 0;
    for (auto* v : candidates_) {
        count = v->event == event ? count + 1 : 1;
        event = v->event;
        const u32 limit = event->def.limit.instances;
        v->result = limit != 0 && count > limit ? PlayResult::LIMIT : PlayResult::PLAYED;
    }
    std::erase_if(candidates_, [](const Voice* v) { return v->result == PlayResult::LIMIT; });

    std::ranges::sort(candidates_, std::ranges::greater{}, [this](const Voice* v) { return v->rankInBus(buses_); });
    std::array<u32, MAX_BUSES> used{};
    for (auto* v : candidates_) {
        bool full = used[MASTER] >= max_voices_.get();
        for (BusId bus = v->bus; bus != MASTER; bus = buses_[bus].parent) {
            const u32 limit = buses_[bus].def.voices;
            full = full || (limit != 0 && used[bus] >= limit);
        }
        if (full && !buses_[v->bus].is_protected) {
            v->result = PlayResult::BUS_FULL;
            continue;
        }
        ++used[MASTER];
        for (BusId bus = v->bus; bus != MASTER; bus = buses_[bus].parent) {
            ++used[bus];
        }
    }
}

void Events::apply(Voice& v, f32 ms) {
    if (buses_[v.bus].paused) {
        return;  // The mixer keeps what it has.
    }
    if (!v.loop && v.playing() && mixer_.position(v.voice) == 0) {
        // The sound card is gone for a moment, or it is still being opened. Nobody wants to hear later what happens now.
        v.ms += ms;
        if (v.ms > LATE_MS) {
            stopVoice(v, 0.0F);
            return;
        }
    }
    auto& event = *v.event;
    if (v.result == PlayResult::PLAYED && !v.playing()) {
        startVoice(v);
    } else if (v.result == PlayResult::PLAYED) {
        if (v.gain != v.sent_gain) {
            mixer_.setGain(v.voice, v.gain);
            v.sent_gain = v.gain;
        }
        if (const f32 pitch = v.speed(); pitch != v.sent_pitch) {
            mixer_.setPitch(v.voice, pitch);
            v.sent_pitch = pitch;
        }
    } else if (v.playing()) {
        stopVoice(v, v.loop ? LOOP_FADE_MS : STEAL_FADE_MS);
        if (!v.loop && v.result != PlayResult::TOO_QUIET) {
            ++event.counts[as<usize>(PlayResult::STOLEN)];
        }
    } else if (!v.loop) {
        ++event.counts[as<usize>(v.result)];
        std::erase_if(event.groups, [&](const Group& group) { return group.voice == v.id; });  // Nobody has heard it, so the next one may try.
    }
    if (!v.playing()) {
        v.ms += ms * v.speed();
    }
}

void Events::startVoice(Voice& v) {
    auto& event = *v.event;
    const bool is_first = v.file == nullptr;
    if (is_first || !std::ranges::contains(event.variants, v.file)) {
        v.file = pick(event);
    }
    if (v.file == nullptr) {
        return;
    }
    v.sound = v.file->sound();
    v.rate = v.sound->info.rate;
    v.sent_gain = v.gain;
    v.sent_pitch = v.speed();
    const u64 start = v.loop ? v.sound->info.loopedFrame(as<u64>(v.ms * v.rate / 1'000.0)) : 0;
    // A loop without an intro is cut out of a wave that goes on, so its first sample can be anywhere.
    const f32 first_fade_ms = v.loop && v.sound->info.loop_start == 0 ? 10.0F : 0.0F;
    v.voice = mixer_.start({.sound = v.sound,
                            .bus = v.bus,
                            .gain = v.gain,
                            .pitch = v.sent_pitch,
                            .fade_ms = start > 0 ? LOOP_FADE_MS : first_fade_ms,
                            .loop = v.loop,
                            .start = start,
                            .duck = event.duck});
    if (is_first) {
        ++event.counts[as<usize>(v.playing() ? PlayResult::PLAYED : PlayResult::BUS_FULL)];
    }
}

void Events::stopVoice(Voice& v, f32 fade_ms) {
    v.ms = as<f64>(mixer_.position(v.voice)) * 1'000.0 / v.rate;
    mixer_.stop(v.voice, fade_ms);
    v.voice = {};
}

const Sounds::Entry* Events::pick(Event& event) {
    auto& files = event.variants;
    auto& rng = ThreadRNG::i();
    if (event.def.pick == Pick::RANDOM && !files.empty()) {
        event.next = rng.rngu(0, files.size() - 1);
    }
    // Those without a sound are left out. In two rounds everybody comes by, wherever this one begins.
    for (usize tries = 0; tries < 2 * files.size(); ++tries) {
        event.next %= files.size();
        if (event.next == 0 && event.def.pick == Pick::SHUFFLE) {
            rng.shuffle(std::span{files});
            if (files.size() > 1 && files.front() == event.last) {
                std::swap(files.front(), files[rng.rngu(1, files.size() - 1)]);
            }
        }
        if (const auto* file = files[event.next++]; file->sound() != nullptr) {
            event.last = file;
            return file;
        }
    }
    return nullptr;
}

std::vector<VoiceInfo> Events::voices() const {
    std::vector<VoiceInfo> ret;
    ret.reserve(voices_.size());
    for (const auto& v : voices_) {
        ret.push_back({.event = v.event->name,
                       .file = v.file != nullptr ? std::string_view{v.file->name()} : std::string_view{},
                       .bus = buses_[v.bus].name,
                       .gain = v.playing() ? v.gain : vec2f{0.0F},
                       .seconds = as<f32>(v.playing() ? as<f64>(mixer_.position(v.voice)) / v.rate : v.ms / 1'000.0),
                       .loop = v.loop,
                       .heard = v.playing()});
    }
    return ret;
}

std::vector<EventInfo> Events::counts() const {
    std::vector<EventInfo> ret;
    ret.reserve(events_.size());
    for (const auto& [_, event] : events_) {
        ret.push_back({.name = event.name, .counts = event.counts});
    }
    return ret;
}
}  // namespace mle::audio
