#pragma once

#include <sol/forward.hpp>

namespace mle {
class Lua;
}  // namespace mle

namespace mle::audio {
/// Adds the table `audio` to this one, with everything that scripts and screens in Lua need of Audio. See res/lua/types.lua.
void addToLua(Lua& lua, sol::table& to);
}  // namespace mle::audio
