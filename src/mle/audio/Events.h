#pragma once

#include <array>
#include <concepts>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Buses.h"
#include "Mixer.h"
#include "Report.h"
#include "Sounds.h"
#include "Tables.h"
#include "mle/core/CVar.h"
#include "mle/math/Types.h"

namespace mle {
/// The name of an event in audio/events.lua. One that is written in the code costs nothing, because the compiler hashes it. Like a string_view, it
/// does not keep the text.
class EventName final {
  public:
    template <usize SIZE>
    consteval EventName(const char (&text)[SIZE]) :  // NOLINT(google-explicit-constructor)
        EventName(std::string_view{text}) {}
    /// For is_crit ? "combat.crit" : "combat.hit". It is a template, so that a text in the code still takes the first one.
    template <std::same_as<const char*> T>
    constexpr EventName(T text) :  // NOLINT(google-explicit-constructor)
        EventName(std::string_view{text}) {}
    EventName(const std::string& text) :  // NOLINT(google-explicit-constructor)
        EventName(std::string_view{text}) {}
    constexpr EventName(std::string_view text) :  // NOLINT(google-explicit-constructor)
        text_(text) {
        for (const char c : text) {  // FNV-1a
            hash_ = (hash_ ^ as<u8>(c)) * 0x100'0000'01B3ULL;
        }
    }

    [[nodiscard]] constexpr std::string_view text() const { return text_; }
    [[nodiscard]] constexpr u64 hash() const { return hash_; }

  private:
    std::string_view text_;
    u64 hash_ = 0xCBF2'9CE4'8422'2325ULL;
};

struct PlayCI {
    std::optional<vec2f> pos{};  ///< On the ground. Without it a sound is in the middle, and as loud as it can be.
    f32 intensity = 1.0F;        ///< Multiplies the volume.
    u64 key = 0;                 ///< Hits with another key do not become one sound, and have a cooldown of their own. For example the kind of enemy.
};

struct Listener {
    vec2f focus{0.0F};  ///< The place on the ground that the camera looks at.
    f32 yaw = 0.0F;     ///< Radians. The camera looks along (sin(yaw), cos(yaw)), so at 0 the right side of the screen is where x grows.
};

/// What became of a call.
enum class PlayResult : u8 {
    PLAYED,
    JOINED,     ///< Made a sound louder that had just started.
    TOO_QUIET,  ///< Mostly because it is too far away.
    COOLDOWN,
    LIMIT,     ///< The event has enough voices.
    BUS_FULL,  ///< The bus, one above it, or audio.voices.
    PAUSED,    ///< The bus is paused.
    NO_SOUND,  ///< Its files are missing, damaged, or still loading.
    STOLEN,    ///< It was played, but another one took its place before it was over.
};
}  // namespace mle

namespace mle::audio {
/// One sound of an event, for tools that show what can be heard. The texts stay until the tables are read again.
struct VoiceInfo {
    std::string_view event;
    std::string_view file;
    std::string_view bus;
    vec2f gain{0.0F};  ///< Left and right, before the bus
    f32 seconds = 0.0F;
    bool loop = false;
    bool heard = false;  ///< False for a loop that is too quiet or has no place. It keeps its time.
};

using PlayCounts = std::array<u32, as<usize>(PlayResult::STOLEN) + 1>;  ///< How often each PlayResult has happened.

struct EventInfo {
    std::string_view name;
    PlayCounts counts{};
};

/// Decides what can be heard. Calls only leave a note. Once per update it makes one sound of many hits, places all of them around the listener, and
/// gives a voice of the mixer to the most important ones.
class Events final {
  public:
    MLE_NO_COPY_MOVE(Events)

    Events(Mixer& mixer, const Buses& buses, Sounds& sounds, const Report& report) :
        mixer_(mixer),
        buses_(buses),
        sounds_(sounds),
        report_(report) {}
    ~Events() = default;

    /// What plays goes on with its new numbers.
    void setTable(const Named<EventDef>& defs);

    void play(EventName name, const PlayCI& ci) { hits_.push_back({.event = &find(name), .ci = ci}); }
    void stopOneShots();
    /// Goes round until stop(). The number belongs to no other loop, also not to one of another Events.
    u64 start(EventName name, const PlayCI& ci);

    // Nothing happens when it has been stopped.
    void stop(u64 id);
    void setPos(u64 id, vec2f pos);
    void setGain(u64 id, f32 gain);
    void setPitch(u64 id, f32 pitch);

    void update(f32 dt, const Listener& listener);

    [[nodiscard]] std::vector<VoiceInfo> voices() const;
    [[nodiscard]] std::vector<EventInfo> counts() const;

  private:
    /// Hits that came shortly after each other
    struct Group {
        u64 key = 0;
        f64 start_ms = 0.0;
        u64 voice = 0;
        f32 loudest = 0.0F;
        f32 total = 0.0F;
    };
    struct Event {
        std::string name;
        EventDef def;
        bool known = false;     // It is in the table.
        bool reported = false;  // That it is not
        BusId bus = MASTER;
        Duck duck;
        std::vector<const Sounds::Entry*> variants;
        usize next = 0;                       // Its place in there
        const Sounds::Entry* last = nullptr;  // The one that was played last
        std::vector<Group> groups;
        PlayCounts counts{};
    };
    struct Hit {
        Event* event = nullptr;
        PlayCI ci;
    };
    struct Voice {
        u64 id = 0;  // Grows from one to the next.
        Event* event = nullptr;
        PlayCI ci;
        bool loop = false;
        vec2f random{0.0F};  // Where it is between the ends of volume and pitch, from 0 to 1.
        f32 boost = 1.0F;    // For the hits that have joined
        f32 pitch = 1.0F;

        const Sounds::Entry* file = nullptr;  // Since it was heard for the first time
        f64 ms = 0.0;                         // Its place in there while the mixer does not have it

        VoiceId voice{};               // None while nobody hears it.
        const Sound* sound = nullptr;  // What it plays. Only good for comparing.
        u32 rate = 0;
        BusId bus = MASTER;
        vec2f sent_gain{0.0F};
        f32 sent_pitch = 0.0F;

        // For one update
        vec2f gain{0.0F};
        f32 loudness = 0.0F;
        PlayResult result = PlayResult::PLAYED;

        [[nodiscard]] bool playing() const { return voice.generation != 0; }
        [[nodiscard]] f32 speed() const;
        [[nodiscard]] auto rankInEvent() const;
        [[nodiscard]] auto rankInBus(const Buses& buses) const;
    };

    Event& find(EventName name);
    Voice* find(u64 id);

    /// PLAYED means that it is one of the voices now, and the others decide.
    PlayResult add(const Hit& hit);
    /// The loudest hit decides what is heard. Without `how`, the others do not count.
    static void join(Group& group, Voice& voice, const Voice& hit, const std::optional<EventDef::Coalesce>& how);
    /// The loudest moment of its file that is still to come
    [[nodiscard]] f32 level(const Voice& v) const;
    void place(Voice& v) const;
    void choose();
    void apply(Voice& v, f32 ms);
    void startVoice(Voice& v);
    void stopVoice(Voice& v, f32 fade_ms);
    static const Sounds::Entry* pick(Event& event);

  private:
    Mixer& mixer_;
    const Buses& buses_;
    Sounds& sounds_;
    const Report& report_;
    CVar<u32> max_voices_{"audio.voices", 64, "How many sounds can be heard at once, without music", {.saved = true, .min = 8, .max = 256}};

    std::unordered_map<u64, Event> events_;  // By the hash of the name. None ever goes away.
    std::vector<Hit> hits_;
    std::vector<Voice> voices_;  // The oldest first
    std::vector<Voice*> candidates_;
    static inline u64 last_id_ = 0;

    f64 time_ms_ = 0.0;
    Listener listener_;
};
}  // namespace mle::audio
