#pragma once

#include <array>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Buses.h"
#include "Mixer.h"
#include "Report.h"
#include "Streams.h"
#include "Tables.h"

namespace mle {
struct MusicCI {
    f32 crossfade_ms = 500.0F;
    MusicSync sync = MusicSync::NOW;
};
}  // namespace mle

namespace mle::audio {
/// Plays one track of audio/music.lua at a time, round and round. Its stems play together, and the state and the parameters of the game say how loud
/// each of them is.
class Music final {
  public:
    MLE_NO_COPY_MOVE(Music)

    Music(Mixer& mixer, Streams& streams, const Buses& buses, const Report& report) :
        mixer_(mixer),
        streams_(streams),
        buses_(buses),
        report_(report) {}
    ~Music() = default;

    /// Takes over from the track before. Nothing happens when it is the same one. And one that can still be heard,
    /// because the next one waits for its moment, goes on where it is.
    void play(std::string_view track, const MusicCI& ci = {});
    void stop(f32 fade_ms = 500.0F);
    /// It stays for the next tracks. All stems play without a state, and in a track that does not have it.
    void setState(std::string_view state, f32 fade_ms = 500.0F);
    /// From 0 to 1. At first all of them are 0. A change takes a moment, so it may come in steps.
    void setParam(std::string_view param, f32 value);
    /// Empty when there is no music.
    [[nodiscard]] const std::string& track() const { return now_.track; }
    /// For what moves to the music: 4.5 is in the middle of the fifth beat of the track. Each time around begins with 0. It is always 0 without music,
    /// and for a track without `bpm`.
    [[nodiscard]] f64 beat() const;

    // For Audio
    void setTable(const Named<TrackDef>& tracks);
    /// For files that have changed. The music goes on at the same place.
    void reload(std::span<const std::string> files);
    void update(f32 dt);

  private:
    using Levels = std::array<f32, SoundInfo::MAX_CHANNELS>;
    struct Playing {
        std::string track;
        TrackDef def;                    // As it was when it began
        std::vector<std::string> stems;  // Those that have a file
        VoiceId voice;
        u64 start = 0;  // The frame where it began, or would have with files that are not damaged
        Levels levels{};
    };

    void begin(const std::string& track, const MusicCI& ci, u64 start);
    [[nodiscard]] u64 place() const;
    [[nodiscard]] Levels levels(const Playing& playing) const;

  private:
    Mixer& mixer_;
    Streams& streams_;
    const Buses& buses_;
    const Report& report_;

    Named<TrackDef> tracks_;
    std::set<std::string> states_;                    // Of all tracks
    std::map<std::string, f32, std::less<>> params_;  // In the same way
    std::string state_;
    bool state_is_new_ = false;
    f32 state_fade_ms_ = 0.0F;  // What is left of it

    Playing now_;
    Playing before_;  // It can be heard until the moment of the new one has come, and while it fades out.
};
}  // namespace mle::audio
