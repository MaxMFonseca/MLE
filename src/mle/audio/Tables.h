#pragma once

#include <expected>
#include <map>
#include <optional>
#include <sol/forward.hpp>
#include <string>
#include <vector>

#include "Dsp.h"
#include "mle/core/FileName.h"
#include "mle/utils/Types.h"

namespace mle {
class Lua;
}  // namespace mle

namespace mle::lua {
class TableReader;
}  // namespace mle::lua

// What the Lua files audio/buses.lua, audio/events.lua and audio/music.lua say. docs/guide.md shows them.
namespace mle::audio {
constexpr const char* MASTER_NAME = "master";

/// A Lua table where every key is a name.
template <typename T>
struct Named : std::map<std::string, T> {
    void read(lua::TableReader& r);
};

struct BusDef {
    std::string parent = MASTER_NAME;
    u32 voices = 0;             ///< So many can be heard at once, together with those of the buses below. 0 has no limit of its own.
    bool is_protected = false;  ///< The limits do not count for its voices.
    bool volume = false;        ///< The player can change it with the CVar audio.volume.<name>.
    f32 gain_db = 0.0F;

    void read(lua::TableReader& r);
};

/// What a snapshot does to a bus.
struct BusEffect {
    f32 gain_db = 0.0F;
    f32 lowpass_hz = LowPass::OFF_HZ;
    bool pause = false;

    void read(lua::TableReader& r);
};

struct BusTable {
    struct Master {
        f32 limiter_db = -1.0F;  ///< Nothing gets louder than this.

        void read(lua::TableReader& r);
    };

    Master master;
    Named<BusDef> buses;  ///< All others. "music", "sfx" and "ui" are always there.
    Named<Named<BusEffect>> snapshots;

    BusTable();
    void read(lua::TableReader& r);
};

/// A number in Lua, or two: then every sound gets another one between them.
struct Range {
    f32 min = 1.0F;
    f32 max = 1.0F;

    static std::expected<Range, std::string> fromLua(const sol::object& v);
};

/// Which of its files an event plays.
enum class Pick : u8 {
    SHUFFLE,  ///< Each of them once before the first one comes again.
    RANDOM,
    IN_ORDER,
};

/// Which voice has to go when an event has too many.
enum class Steal : u8 {
    QUIETEST,  ///< This can be the new one.
    OLDEST,
    NONE,  ///< The new one is not played.
};

struct EventDef {
    struct Limit {
        u32 instances = 0;  ///< 0 has no limit.
        f32 cooldown_ms = 0.0F;
        Steal steal = Steal::QUIETEST;

        void read(lua::TableReader& r);
    };
    /// Many hits in a short time are one sound, that is a bit louder.
    struct Coalesce {
        f32 window_ms = 80.0F;
        f32 gain_per_doubling = 0.08F;
        f32 max_gain = 1.2F;

        void read(lua::TableReader& r);
    };
    /// Distances are on the ground, from the focus of the listener.
    struct Spatial {
        f32 near = 5.0F;  ///< Up to here a sound has its full loudness.
        f32 far = 40.0F;  ///< From here on it is silent. Half the way it has a quarter of its gain.
        f32 pan = 0.6F;   ///< How far it goes to the left and right: 0 stays in the middle, 1 is only on one side at the end.

        void read(lua::TableReader& r);
    };
    struct Ducking {
        std::string bus;
        f32 gain_db = -6.0F;
        f32 attack_ms = 20.0F;
        f32 release_ms = 300.0F;

        void read(lua::TableReader& r);
    };

    std::string bus = "sfx";
    i32 priority = 100;  ///< When a bus is full, the highest ones can be heard.
    std::vector<FileName> variants;
    Pick pick = Pick::SHUFFLE;
    Range volume;
    Range pitch;
    Limit limit;
    std::optional<Coalesce> coalesce;
    std::optional<Spatial> spatial;
    std::optional<Ducking> duck;

    void read(lua::TableReader& r);
};

/// How loud a stem is. A number in Lua, or the name of a parameter of the game.
struct StemLevel {
    f32 gain = 0.0F;
    std::string param;

    static std::expected<StemLevel, std::string> fromLua(const sol::object& v);
};

struct TrackDef {
    std::string bus = "music";
    f32 volume = 1.0F;
    f32 bpm = 0.0F;                  ///< Beats per minute. 0: nobody knows. Then a bar is as long as the loop.
    u32 beats = 4;                   ///< In a bar
    Named<FileName> stems;           ///< They play together. Without a text when the file is missing.
    Named<Named<StemLevel>> states;  ///< A stem that a state does not name is silent.

    void read(lua::TableReader& r);
};

struct Tables {
    BusTable buses;
    Named<EventDef> events;
    Named<TrackDef> tracks;

    /// Reads the three files. One that is not there counts as empty. Everything that is wrong is logged with its line, and the rest is used:
    /// a wrong value is as if nobody had written it, and all buses and files that are named in here exist.
    static Tables read(Lua& lua);
};
}  // namespace mle::audio
