#pragma once

#include <array>
#include <set>
#include <sol/sol.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Tree.h"
#include "mle/core/Result.h"
#include "mle/lua/Fn.h"
#include "mle/lua/Lua.h"
#include "mle/lua/TableWriter.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class Keys;

/// The half of the UI that is written in Lua: Core.lua. It runs the components of the game, and calls the functions below for every element
/// that is new, different or gone.
class LuaCore final {
  public:
    MLE_NO_COPY_MOVE(LuaCore)

    struct CreateInfo {
        Lua* lua = nullptr;
        Tree* tree = nullptr;
        Keys* keys = nullptr;
    };
    using CI = CreateInfo;

    /// From now on files have the global names ui, live and tr.
    explicit LuaCore(CI ci);
    ~LuaCore();

    /// Calls a function of the core. What goes wrong is in the log then.
    template <typename R = void, typename... Args>
    Expected<R> call(Literal function, Args&&... args) {  // NOLINT(modernize-use-nodiscard)
        watchGlobals();
        return lua::Fn{core_.raw_get<sol::object>(function.text)}.call<R>(std::forward<Args>(args)...);
    }

    /// Calls a handler of an element. Everything can be another one after that. Returns false when the element is gone or has no such handler.
    template <typename... Args>
    bool send(Id id, std::string_view key, Args&&... args) {
        return call<bool>("send", id.node, id.birth, key, std::forward<Args>(args)...).value_or(false);
    }
    /// The same for an entry of on_action
    bool action(Id id, std::string_view name) { return call<bool>("action", id.node, id.birth, name).value_or(false); }

    /// Scripts can read this value as live.<name>.
    void set(std::string_view name, lua::Record& record);

    /// A mistake is told only once. After this all of them are told again.
    void forgetMistakes() { told_.clear(); }

  private:
    /// The game can set another G at any time. The core gets it, and scripts see what the core makes of it.
    void watchGlobals();

    // For the core
    static LuaCore& of(lua_State* L);
    static int create(lua_State* L);
    static int apply(lua_State* L);
    static int order(lua_State* L);
    static int remove(lua_State* L);
    static int raise(lua_State* L);
    static int report(lua_State* L);
    static int loading(lua_State* L);
    static int require(lua_State* L);
    static int text(lua_State* L);

    /// functions: one of them has made the table, most likely the first one
    void tell(const std::string& path, std::string text, const std::vector<sol::object>& functions, const sol::object& table, const std::string& key);

  private:
    struct Watched {
        const char* name;
        sol::object real{};
        const void* seen = nullptr;  // What the core has made of it
    };

    Lua* lua_;
    Tree* tree_;
    Keys* keys_;
    sol::table core_;
    std::array<Watched, 3> watched_{{{.name = "G"}, {.name = "C"}, {.name = "cvars"}}};
    std::set<std::string> told_;  // Mistakes, by their places and by their elements
    std::vector<u32> nodes_;      // For order()
};
}  // namespace mle::ui
