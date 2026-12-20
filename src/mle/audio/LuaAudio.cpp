#include "LuaAudio.h"

#include <optional>
#include <string>
#include <string_view>

#include "Audio.h"
#include "mle/lua/TableReader.h"

namespace mle::audio {
namespace {
struct PlayOptions {
    PlayCI ci;

    void read(lua::TableReader& r) {
        r.opt("pos", ci.pos);
        r.opt("intensity", ci.intensity, {.min = 0});
        r.opt("key", ci.key);
    }
};

struct MusicOptions {
    MusicCI ci;

    void read(lua::TableReader& r) {
        r.opt("crossfade_ms", ci.crossfade_ms, {.min = 0, .max = 60'000});
        r.opt("sync", ci.sync);
    }
};

/// Without a table, or with a mistake in it, the usual ones.
template <typename T>
T readOptions(const std::optional<sol::table>& table) {
    return table ? lua::read<T>(*table, "options").value_or(T{}) : T{};
}
}  // namespace

void addToLua(Lua& lua, sol::table& to) {
    auto table = lua.createTable();
    table["play"] = [](std::string_view event, const std::optional<sol::table>& options) { Audio::i().play(event, readOptions<PlayOptions>(options).ci); };
    table["music"] = [](const std::optional<std::string>& track, const std::optional<sol::table>& options) {
        const auto ci = readOptions<MusicOptions>(options).ci;
        if (track) {
            Audio::i().music().play(*track, ci);
        } else {
            Audio::i().music().stop(ci.crossfade_ms);
        }
    };
    table["music_state"] = [](std::string_view state, std::optional<f32> fade_ms) { Audio::i().music().setState(state, fade_ms.value_or(500.0F)); };
    table["music_param"] = [](std::string_view param, f32 value) { Audio::i().music().setParam(param, value); };
    table["snapshot"] = [](std::string_view name, bool on) { Audio::i().setSnapshot(name, on); };
    to["audio"] = table;
}
}  // namespace mle::audio
