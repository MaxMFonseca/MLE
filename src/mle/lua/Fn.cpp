#include "Fn.h"

#include "Errors.h"

namespace mle::lua {
void Fn::set(const sol::object& value) {
    if (typeOf(value) == sol::type::function) {
        fn_ = value.as<sol::main_protected_function>();
    }
}

void Fn::reportError(const std::string& message) const {
    // "return f()" leaves no trace of its line, but it is in this function.
    Lua::of(fn_.lua_state()).reportError(hasPlace(message) ? message : fmt::format("{}: {}", where(), message));
}

std::string Fn::where() const {
    lua_State* const L = fn_.lua_state();
    lua_Debug info{};
    fn_.push(L);
    lua_getinfo(L, ">S", &info);
    return fmt::format("{}:{}", fileOf(info.source), info.linedefined);
}
}  // namespace mle::lua
