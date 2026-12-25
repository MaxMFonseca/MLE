#pragma once

#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "Buses.h"
#include "Events.h"
#include "Mixer.h"
#include "Music.h"
#include "Report.h"
#include "Sounds.h"
#include "Streams.h"
#include "VoiceHnd.h"
#include "mle/core/CVar.h"
#include "mle/core/Service.h"
#include "mle/core/Threads.h"

namespace mle {
class Lua;

namespace audio {
/// For tools that show the mix. The texts stay until the tables are read again.
struct BusInfo {
    std::string_view name;
    std::string_view parent;  ///< Empty for the master.
    Meter meter;
};
}  // namespace audio

/// Everything that can be heard. The game only names events and music, what they are is in audio/events.lua, audio/music.lua and audio/buses.lua.
/// Without a sound card everything works the same, only silently. Main thread only.
///
/// Audio::i().play("combat.enemy_hurt", {.pos = pos, .key = family});
/// beam_ = Audio::i().start("skill.beam", {.pos = pos});  // A VoiceHnd. It sounds for as long as there is one.
/// Audio::i().music().play("forest", {.crossfade_ms = 800, .sync = MusicSync::BAR});
class Audio final {
    MLE_SERVICE(Audio)

  public:
    struct CreateInfo {
        bool device = true;  ///< False: there is no sound card, and render() gives what it would play. For tests and tools.
    };
    using CI = CreateInfo;

    void init() { init(CI{}); }
    void init(const CI& ci);
    void shutdown();

    /// Reads the tables. Without Lua, the last ones stay.
    void setLua(Lua* lua);
    /// For files that have changed, by their names, like "audio/events.lua" and "sounds/hit.wav". Those that are not about sound do not matter.
    void reload(std::span<const std::string> files);

    /// Fire and forget.
    void play(EventName event, const PlayCI& ci = {}) { events_.play(event, ci); }
    /// Goes round between the loop points of the file, for as long as somebody has the handle. When nobody can hear it, it goes on without costs.
    [[nodiscard]] VoiceHnd start(EventName event, const PlayCI& ci = {}) { return VoiceHnd{events_.start(event, ci)}; }
    /// Ends what play() has started, for example when the player leaves a paused game. Buses with protected = true, like ui, go on.
    void stopOneShots() { events_.stopOneShots(); }
    /// Once per update, or whenever it moves.
    void setListener(const Listener& listener) {
        MLE_ASSERT_THREAD(MAIN);
        listener_ = listener;
    }

    [[nodiscard]] audio::Music& music() {
        MLE_ASSERT_THREAD(MAIN);
        return music_;
    }

    /// Switches a part of audio/buses.lua on or off, for example while the game is paused. Several can be on.
    void setSnapshot(std::string_view name, bool on) { buses_.setSnapshot(name, on); }
    /// Somebody works in another window. The setting audio.mute_in_background decides what that means.
    void setInBackground(bool in_background) { in_background_ = in_background; }

    /// Once per update, after everything that plays a sound.
    void update(f32 dt);

    /// Without a device: fills `out` with the next frames, left and right next to each other, 48000 per second.
    void render(std::span<f32> out);

    [[nodiscard]] std::vector<audio::VoiceInfo> voices() const { return events_.voices(); }
    /// What became of the calls for each event.
    [[nodiscard]] std::vector<audio::EventInfo> counts() const { return events_.counts(); }
    [[nodiscard]] std::vector<audio::BusInfo> buses() const;

  private:
    friend class VoiceHnd;

    void readTables();
    void run(const std::stop_token& stop);

  private:
    CVar<bool> mute_in_background_{"audio.mute_in_background", false, "Silence while another window is in front", {.saved = true}};
    bool in_background_ = false;

    audio::Report report_;
    audio::Streams streams_{openSoundFile};
    audio::Mixer mixer_;
    audio::Buses buses_{mixer_, report_};
    audio::Sounds sounds_{mixer_};
    audio::Events events_{mixer_, buses_, sounds_, report_};
    audio::Music music_{mixer_, streams_, buses_, report_};
    Listener listener_;
    std::jthread thread_;  // Opens the sound card and reads the streams.
};
}  // namespace mle
