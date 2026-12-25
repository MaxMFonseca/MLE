#pragma once

#include <sol/forward.hpp>

namespace mle {
class Lua;
}  // namespace mle

namespace mle::input {
/// Adds the table `input` to this one, with everything that scripts and screens in Lua need of Input. See res/lua/types.lua.
void addToLua(Lua& lua, sol::table& to);
}  // namespace mle::input
