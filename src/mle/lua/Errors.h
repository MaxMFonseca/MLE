#pragma once

#include <map>
#include <string>
#include <string_view>

struct lua_State;

namespace mle::lua {
/// How Lua calls the types of C++. The keys are what sol::detail::demangle<T>() returns.
using TypeNames = std::map<std::string, std::string, std::less<>>;
/// Text, numbers and tables. The classes come from Lua::newUsertype().
[[nodiscard]] TypeNames builtinTypeNames();

struct Place {
    std::string file{};
    int line = 0;  ///< 0 when only the file is known

    /// "ai.lua:12: " or nothing
    [[nodiscard]] std::string prefix() const;
};
/// The line of Lua that runs. While a function of the engine runs, that is the one that has called it.
[[nodiscard]] Place currentPlace(lua_State* L);
/// Whether a message starts with "ai.lua:12:".
[[nodiscard]] bool hasPlace(std::string_view message);

/// "ui/Menu.lua" for the source of a function, which Lua keeps as "@ui/Menu.lua". Lua's own short_src cuts long names.
[[nodiscard]] std::string fileOf(const char* source);
/// Puts the whole name back into a message of Lua that begins with a part of it: "...ts/bob_menu.lua:3: unexpected symbol"
[[nodiscard]] std::string withWholeName(std::string_view message, std::string_view file);

/// Puts a text on the stack.
void pushText(lua_State* L, std::string_view text);
/// Puts a message on the stack with the calls behind it, unless it has them. Then it is complete, and nobody puts another place in front of it.
void pushWithStack(lua_State* L, const std::string& message);

/// The message handler of every protected call. It gives an error its place and the stack, and says it in the words of Lua when a
/// script has called a C++ function with a wrong argument.
int addTraceback(lua_State* L);

/// __index and __newindex of C++ classes, for names they do not have.
int readUnknownMember(lua_State* L);
int writeUnknownMember(lua_State* L);

/// __index of the globals. A script may not read one that is not there. C++ may. While a file runs, it is also what makes Data.
int readUnknownGlobal(lua_State* L);
/// __newindex of what files see as the globals. It is an error, because whoever writes one has most likely forgotten the word local, and
/// string = "x" in one mod would break all others.
int writeGlobal(lua_State* L);
}  // namespace mle::lua
