#include "Tables.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <ranges>
#include <span>
#include <string_view>

#include "Mixer.h"
#include "mle/lua/TableReader.h"

namespace mle::audio {
namespace {
constexpr f32 MAX_VOLUME = 4.0F;  // 12 dB
constexpr f32 MIN_PITCH = 0.1F;
constexpr lua::Limits DECIBEL{.min = -80, .max = 12};
constexpr lua::Limits MILLISECONDS{.min = 0, .max = 60'000};

/// Looks at the names of other things when all tables are there, and reports them like a TableReader does.
struct Checker {
    Lua& lua;
    std::string table{};                            // "events"
    std::map<std::string, std::string> mistakes{};  // By the path in the table, like jump.bus

    void fail(const std::string& path, std::string_view text) { mistakes.emplace(path, text); }

    /// False when the name is not one of them.
    [[nodiscard]] bool exists(const std::string& path, std::string_view what, const std::string& name, std::span<const std::string> names) {
        if (std::ranges::contains(names, name)) {
            return true;
        }
        fail(path, fmt::format("there is no {} \"{}\"{}", what, name, lua::detail::suggest(name, names)));
        return false;
    }

    void report() const {
        if (mistakes.empty()) {
            return;
        }
        const auto module = "audio/" + table;
        const auto paths = std::views::keys(mistakes);
        // Maybe it was a mod. This is asked once for all of them, because the files run again for it.
        auto histories = lua.history(module, {paths.begin(), paths.end()});
        for (const auto& [path, text] : mistakes) {
            const auto& changes = histories[path];
            const auto place = lua.whereIs(path, changes.empty() ? module + ".lua" : changes.back().file);
            lua.reportError(fmt::format("{}: {}{}{}: {}", place, table, path.starts_with('[') ? "" : ".", path, text));
        }
        lua.markFailed(module);
    }
};

template <typename T>
std::vector<std::string> namesOf(const Named<T>& map) {
    const auto names = std::views::keys(map);
    return {names.begin(), names.end()};
}

/// Returns the names of all buses.
std::vector<std::string> checkBuses(Checker& checker, BusTable& table) {
    auto& buses = table.buses;
    while (buses.size() >= MAX_BUSES) {
        const auto last = std::prev(buses.end());
        checker.fail(lua::joinPath("", last->first), fmt::format("only {} buses are possible", MAX_BUSES));
        buses.erase(last);
    }
    auto names = namesOf(buses);
    names.emplace_back(MASTER_NAME);

    for (auto& [name, bus] : buses) {
        if (!checker.exists(lua::joinPath("", name) + ".parent", "bus", bus.parent, names)) {
            bus.parent = MASTER_NAME;
        }
    }
    for (auto& [name, bus] : buses) {
        const auto* up = &bus;
        for (usize steps = 0; up != nullptr && steps < buses.size(); ++steps) {
            const auto it = buses.find(up->parent);
            up = it == buses.end() ? nullptr : &it->second;
        }
        if (up != nullptr) {
            checker.fail(lua::joinPath("", name) + ".parent", "this way goes in a circle and never gets to the master");
            bus.parent = MASTER_NAME;
        }
    }
    for (auto& [name, effects] : table.snapshots) {
        const auto path = lua::joinPath("snapshots", name);
        std::erase_if(effects, [&](const auto& effect) { return !checker.exists(lua::joinPath(path, effect.first), "bus", effect.first, names); });
        if (const auto master = effects.find(MASTER_NAME); master != effects.end() && master->second.gain_db > 0.0F) {
            checker.fail(fmt::format("{}.{}.gain_db", path, MASTER_NAME), "the master can only get quieter");
        }
    }
    return names;
}

void checkEvents(Checker& checker, Named<EventDef>& events, std::span<const std::string> buses) {
    for (auto& [name, event] : events) {
        const auto path = lua::joinPath("", name);
        if (!checker.exists(path + ".bus", "bus", event.bus, buses)) {
            event.bus = EventDef{}.bus;
        }
        if (event.duck && !checker.exists(path + ".duck.bus", "bus", event.duck->bus, buses)) {
            event.duck.reset();
        }
    }
}

void checkTracks(Checker& checker, Named<TrackDef>& tracks, std::span<const std::string> buses) {
    for (auto& [name, track] : tracks) {
        const auto path = lua::joinPath("", name);
        if (!checker.exists(path + ".bus", "bus", track.bus, buses)) {
            track.bus = TrackDef{}.bus;
        }
        for (const auto& [state, levels] : track.states) {
            for (const auto& stem : std::views::keys(levels)) {
                std::ignore = checker.exists(lua::joinPath(lua::joinPath(path + ".states", state), stem), "stem", stem, namesOf(track.stems));
            }
        }
    }
}
}  // namespace

template <typename T>
void Named<T>::read(lua::TableReader& r) {
    for (const auto& name : r.otherKeys()) {
        if (!name.empty() && !name.starts_with('[')) {
            r.opt(name, (*this)[name]);
        }
    }
}

void BusDef::read(lua::TableReader& r) {
    r.opt("parent", parent);
    r.opt("voices", voices, {.min = 1, .max = MAX_VOICES});
    r.opt("protected", is_protected);
    r.opt("volume", volume);
    r.opt("gain_db", gain_db, DECIBEL);
}

void BusEffect::read(lua::TableReader& r) {
    r.opt("gain_db", gain_db, DECIBEL);
    r.opt("lowpass_hz", lowpass_hz, {.min = 20, .max = LowPass::OFF_HZ});
    r.opt("pause", pause);
}

BusTable::BusTable() {
    buses["music"] = {.volume = true};
    buses["sfx"] = {.volume = true};
    buses["ui"] = {.is_protected = true, .volume = true};
}

void BusTable::Master::read(lua::TableReader& r) {
    r.opt("limiter_db", limiter_db, {.min = -40, .max = 0});
}

void BusTable::read(lua::TableReader& r) {
    r.opt(MASTER_NAME, master);
    r.opt("snapshots", snapshots);
    buses.read(r);
}

std::expected<Range, std::string> Range::fromLua(const sol::object& v) {
    const auto range_r = lua::to<vec2f>(v);
    if (!range_r || std::min(range_r->x, range_r->y) < 0.0F || std::max(range_r->x, range_r->y) > MAX_VOLUME) {
        return lua::detail::expectedGot(fmt::format("a number from 0 to {}, or two like {{ 0.9, 1.1 }}", MAX_VOLUME), v);
    }
    return Range{.min = range_r->x, .max = range_r->y};
}

void EventDef::Limit::read(lua::TableReader& r) {
    r.opt("instances", instances, {.min = 1});
    r.opt("cooldown_ms", cooldown_ms, MILLISECONDS);
    r.opt("steal", steal);
}

void EventDef::Coalesce::read(lua::TableReader& r) {
    r.opt("window_ms", window_ms, MILLISECONDS);
    r.opt("gain_per_doubling", gain_per_doubling, {.min = 0, .max = 1});
    r.opt("max_gain", max_gain, {.min = 1, .max = MAX_VOLUME});
}

void EventDef::Spatial::read(lua::TableReader& r) {
    r.opt("near", near, {.min = 0});
    r.opt("far", far, {.min = 0});
    r.opt("pan", pan, {.min = 0, .max = 1});
    if (far <= near) {
        r.fail("far", fmt::format("has to be larger than near, but {} is not larger than {}", far, near));
        far = near + 1.0F;
    }
}

void EventDef::Ducking::read(lua::TableReader& r) {
    r.req("bus", bus);
    r.opt("gain_db", gain_db, {.min = DECIBEL.min, .max = 0});
    r.opt("attack_ms", attack_ms, MILLISECONDS);
    r.opt("release_ms", release_ms, MILLISECONDS);
}

void EventDef::read(lua::TableReader& r) {
    r.opt("bus", bus);
    r.opt("priority", priority);
    r.req("variants", variants);
    r.opt("pick", pick);
    r.opt("volume", volume);
    r.opt("pitch", pitch);
    if (std::min(pitch.min, pitch.max) < MIN_PITCH) {
        r.fail("pitch", fmt::format("expected at least {}, got {}", MIN_PITCH, std::min(pitch.min, pitch.max)));
        pitch = {};
    }
    r.opt("limit", limit);
    r.opt("coalesce", coalesce);
    r.opt("spatial", spatial);
    r.opt("duck", duck);
}

std::expected<StemLevel, std::string> StemLevel::fromLua(const sol::object& v) {
    if (auto param_r = lua::to<std::string>(v)) {
        return StemLevel{.param = std::move(*param_r)};
    }
    const auto gain_r = lua::to<f32>(v);
    if (!gain_r || *gain_r < 0.0F || *gain_r > MAX_VOLUME) {
        return lua::detail::expectedGot(fmt::format("a number from 0 to {}, or the name of a parameter", MAX_VOLUME), v);
    }
    return StemLevel{.gain = *gain_r, .param = {}};
}

void TrackDef::read(lua::TableReader& r) {
    r.opt("bus", bus);
    r.opt("volume", volume, {.min = 0, .max = MAX_VOLUME});
    r.opt("bpm", bpm, {.min = 20, .max = 400});
    r.opt("beats", beats, {.min = 1, .max = 32});
    r.req("stems", stems);
    if (stems.size() > SoundInfo::MAX_CHANNELS) {
        r.fail("stems", fmt::format("only {} stems are possible, not {}", SoundInfo::MAX_CHANNELS, stems.size()));
        stems.clear();
    }
    r.opt("states", states);
}

Tables Tables::read(Lua& lua) {
    const auto read_file = [&lua]<typename T>(const std::string& name, T& out) {
        // With require() it would be an error that a game does not have this file.
        const auto table_r = lua.run(fmt::format("try_require(\"audio/{}\")", name));
        if (table_r.has_value() && table_r->valid()) {
            out = lua::read<T>(*table_r, name).value_or(T{});
        }
    };
    Tables ret;
    read_file("buses", ret.buses);
    read_file("events", ret.events);
    read_file("music", ret.tracks);

    std::array checkers{Checker{lua, "buses"}, Checker{lua, "events"}, Checker{lua, "music"}};
    const auto buses = checkBuses(checkers[0], ret.buses);
    checkEvents(checkers[1], ret.events, buses);
    checkTracks(checkers[2], ret.tracks, buses);
    std::ranges::for_each(checkers, &Checker::report);
    return ret;
}
}  // namespace mle::audio
