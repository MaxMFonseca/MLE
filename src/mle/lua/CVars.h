#pragma once

namespace mle {
class Lua;
}

namespace mle::lua {
/// Gives scripts the table cvars, for the main thread:
///
/// cvars["ui.scale"] = 1.5            -- Also reads it: bool, number or text. An enum is a text in lower case.
/// cvars.info("ui.scale")             -- { type = "number", min = 0.7, max = 1.5, step = 0.05 }, with choices for an enum: see CVarInfo
/// cvars.reset("ui.scale", "gfx.fps") -- Back to their defaults. Everything that is no text is left out.
void addCVars(Lua& lua);
}  // namespace mle::lua
