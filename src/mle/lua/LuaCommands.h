#pragma once

#include "Lua.h"
#include "mle/core/ConCmd.h"

namespace mle {
/// The commands for the terminal that every program with a Lua state has: "lua" and "why".
class LuaCommands final {
  public:
    MLE_NO_COPY_MOVE(LuaCommands)
    explicit LuaCommands(Lua& lua);
    ~LuaCommands() = default;

  private:
    /// Says which files have made a value in the data, for example for "why weapon.cinder_bow.damage".
    void printHistory(const ConArgs& args);

    Lua& lua_;
    ConCmd lua_cmd_;
    ConCmd why_cmd_;
};
}  // namespace mle
