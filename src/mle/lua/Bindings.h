#pragma once

namespace mle {
class Lua;
}

namespace mle::lua {
/// The types of the engine that scripts can use without a window: Vec2f, Rectf, Color, Stopwatch and so on. See res/mle/types.lua.
void addBindings(Lua& lua);
}  // namespace mle::lua
