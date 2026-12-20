#include "Music.h"

#include <algorithm>
#include <ranges>

namespace mle::audio {
namespace {
constexpr f32 PARAM_MS = 200.0F;
constexpr MusicCI SAME_MUSIC{.crossfade_ms = 100.0F};  // For the same track at the same place.

std::vector<std::string> namesOf(const auto& names) {
    return {names.begin(), names.end()};
}
}  // namespace

void Music::play(std::string_view track, const MusicCI& ci) {
    if (track == now_.track) {
        return;
    }
    if (!tracks_.contains(std::string{track})) {
        report_.unknown("music", track, namesOf(std::views::keys(tracks_)));
        return;
    }
    // Nobody has heard the other one yet, so this one just goes on.
    const u64 place = track == before_.track && mixer_.position(now_.voice) == 0 ? mixer_.position(before_.voice) : 0;
    begin(std::string{track}, place > 0 ? SAME_MUSIC : ci, place);
}

void Music::stop(f32 fade_ms) {
    mixer_.stop(now_.voice, fade_ms);
    now_ = {};
    before_ = {};
}

void Music::setState(std::string_view state, f32 fade_ms) {
    if (state == state_) {
        return;
    }
    if (!state.empty() && !states_.contains(std::string{state})) {
        report_.unknown("state of the music", state, namesOf(states_));
        return;
    }
    state_ = state;
    state_is_new_ = true;
    state_fade_ms_ = fade_ms;
}

void Music::setParam(std::string_view param, f32 value) {
    if (const auto it = params_.find(param); it != params_.end()) {
        it->second = value > 0.0F ? std::min(value, 1.0F) : 0.0F;  // Also when it is no number
    } else {
        report_.unknown("parameter of the music", param, namesOf(std::views::keys(params_)));
    }
}

void Music::setTable(const Named<TrackDef>& tracks) {
    tracks_ = tracks;
    states_.clear();
    const auto old_params = std::exchange(params_, {});
    for (const auto& track : std::views::values(tracks_)) {
        for (const auto& [state, levels] : track.states) {
            states_.insert(state);
            for (const auto& level : std::views::values(levels)) {
                if (!level.param.empty()) {
                    const auto old = old_params.find(level.param);
                    params_[level.param] = old != old_params.end() ? old->second : 0.0F;
                }
            }
        }
    }

    const auto it = tracks_.find(now_.track);
    if (it == tracks_.end()) {
        stop();
    } else if (it->second.stems != now_.def.stems || it->second.bus != now_.def.bus) {
        begin(now_.track, SAME_MUSIC, place());
    } else {
        now_.def = it->second;
        mixer_.setGain(now_.voice, vec2f{now_.def.volume});
    }
}

void Music::reload(std::span<const std::string> files) {
    if (std::ranges::any_of(now_.def.stems, [&](const auto& stem) { return std::ranges::contains(files, stem.second.text); })) {
        begin(now_.track, SAME_MUSIC, place());
    }
}

f64 Music::beat() const {
    return mixer_.seconds(now_.voice) * now_.def.bpm / 60.0;
}

u64 Music::place() const {
    const u64 ret = mixer_.position(now_.voice);
    return ret > 0 ? ret : now_.start;
}

void Music::begin(const std::string& track, const MusicCI& ci, u64 start) {
    Playing next{.track = track, .def = tracks_.at(track), .stems = {}, .voice = {}, .start = start};
    std::vector<std::string> files;
    for (const auto& [stem, file] : next.def.stems) {
        if (!file.text.empty()) {  // One that is missing was reported with the table. The others can do without it.
            next.stems.push_back(stem);
            files.push_back(file.text);
        }
    }
    if (files.empty()) {
        mixer_.stop(now_.voice, ci.crossfade_ms);
    } else {
        const f64 bar_ms = now_.def.bpm > 0.0F ? 60'000.0 * now_.def.beats / now_.def.bpm : 0.0;
        next.levels = levels(next);
        next.voice = mixer_.start({.stream = streams_.open({.files = std::move(files), .loop = true, .start = start}),
                                   .bus = buses_.find(next.def.bus),
                                   .gain = vec2f{next.def.volume},
                                   .fade_ms = ci.crossfade_ms,
                                   .stems = next.levels,
                                   .take_over = {.from = now_.voice, .sync = ci.sync, .bar_ms = bar_ms, .fade_ms = ci.crossfade_ms}});
    }
    if (mixer_.position(now_.voice) > 0) {  // Otherwise nobody has heard it.
        before_ = std::move(now_);
    }
    now_ = std::move(next);
}

Music::Levels Music::levels(const Playing& playing) const {
    Levels ret{};
    const auto state = playing.def.states.find(state_);
    for (usize i = 0; i < playing.stems.size(); ++i) {
        if (state == playing.def.states.end()) {
            ret[i] = 1.0F;
        } else if (const auto level = state->second.find(playing.stems[i]); level != state->second.end()) {
            const auto param = params_.find(level->second.param);
            ret[i] = param != params_.end() ? param->second : level->second.gain;
        }
    }
    if (playing.stems.size() == 1) {
        ret.fill(ret.front());  // Its file may have stems of its own.
    }
    return ret;
}

void Music::update(f32 dt) {
    for (auto* playing : {&before_, &now_}) {
        if (const auto next = levels(*playing); next != playing->levels || state_is_new_) {
            // Parameters change in steps, and must not hurry a state that still fades.
            mixer_.setStems(playing->voice, next, state_is_new_ ? state_fade_ms_ : std::max(PARAM_MS, state_fade_ms_));
            playing->levels = next;
        }
    }
    state_is_new_ = false;
    state_fade_ms_ = std::max(0.0F, state_fade_ms_ - (dt * 1'000.0F));
}
}  // namespace mle::audio
