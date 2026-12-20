#include "CVars.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <optional>
#include <sol/sol.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "Errors.h"
#include "Lua.h"
#include "ToString.h"
#include "mle/core/CVar.h"
#include "mle/core/Console.h"
#include "mle/utils/String.h"

// Lua reports errors with a long jump that skips C++ destructors, so nothing is alive when lua_error() is called.

namespace mle::lua {
namespace {
/// Puts a message on the stack.
bool fail(lua_State* L, std::string_view message) {
    pushText(L, currentPlace(L).prefix() + std::string{message});
    return false;
}

/// The CVar whose name is there on the stack, or nullptr and a message on the stack.
CVarBase* findVar(lua_State* L, int index) {
    const auto name = describe(sol::object{L, index});
    if (lua_type(L, index) == LUA_TSTRING) {
        const std::string_view text = lua_tostring(L, index);
        if (auto* const var = Console::i().find(text); var != nullptr) {
            return var;
        }
        auto names = Console::i().search("");
        std::erase_if(names, [](const std::string& n) { return Console::i().find(n) == nullptr; });
        if (const auto match = closestMatch(text, names); !match.empty()) {
            fail(L, fmt::format("there is no CVar {}, did you mean \"{}\"?", name, match));
            return nullptr;
        }
    }
    fail(L, fmt::format("there is no CVar {}", name));
    return nullptr;
}

/// "a number from 0.7 to 1.5"
std::string expected(const CVarInfo& info) {
    switch (info.type) {
        case CVarInfo::Type::BOOL:
            return "true or false";
        case CVarInfo::Type::NUMBER: {
            std::string text = info.step == 1.0 ? "a whole number" : "a number";
            text += info.min ? fmt::format(" from {}", *info.min) : "";
            text += info.max ? fmt::format("{} to {}", info.min ? "" : " up", *info.max) : "";
            return text;
        }
        case CVarInfo::Type::ENUM:
            return fmt::format("one of \"{}\"", fmt::join(info.choices, "\", \""));
        case CVarInfo::Type::BINDING:
            return "keys like \"space, pad:a\"";
        case CVarInfo::Type::TEXT:
            break;
    }
    return "a text in one line";
}

/// Leaves the value on the stack, or a message when it returns false.
bool pushValue(lua_State* L) {
    const auto* const var = findVar(L, 2);
    if (var == nullptr) {
        return false;
    }
    const auto text = var->toString();
    switch (var->info().type) {
        case CVarInfo::Type::BOOL:
            lua_pushboolean(L, text == "true" ? 1 : 0);
            break;
        case CVarInfo::Type::NUMBER:
            lua_pushnumber(L, strTo<f64>(text).value_or(0.0));  // So the f32 0.1 is 0.1 in Lua too
            break;
        case CVarInfo::Type::ENUM:
        case CVarInfo::Type::TEXT:
        case CVarInfo::Type::BINDING:
            pushText(L, text);
            break;
    }
    return true;
}

/// Leaves a message on the stack when it returns false.
bool setValue(lua_State* L) {
    auto* const var = findVar(L, 2);
    if (var == nullptr) {
        return false;
    }
    const auto info = var->info();
    const int type = lua_type(L, 3);
    bool ok = false;
    switch (info.type) {
        case CVarInfo::Type::BOOL:
            ok = type == LUA_TBOOLEAN && !isError(var->setFromString(lua_toboolean(L, 3) != 0 ? "1" : "0"));
            break;
        case CVarInfo::Type::NUMBER:
            ok = type == LUA_TNUMBER && !isError(var->setFromString(fmt::format("{}", lua_tonumber(L, 3))));
            break;
        case CVarInfo::Type::ENUM:
        case CVarInfo::Type::TEXT:
        case CVarInfo::Type::BINDING:
            ok = type == LUA_TSTRING && !isError(var->setFromString(lua_tostring(L, 3)));
            break;
    }
    return ok || fail(L, fmt::format("the CVar \"{}\" expects {}, not {}", var->name(), expected(info), describe(sol::object{L, 3})));
}

bool pushInfo(lua_State* L) {
    const auto* const var = findVar(L, 1);
    if (var == nullptr) {
        return false;
    }
    const auto info = var->info();
    lua_newtable(L);
    pushText(L, toLower(enumName(info.type)));
    lua_setfield(L, -2, "type");
    const auto add = [L](const char* name, const std::optional<f64>& number) {
        if (number) {
            lua_pushnumber(L, *number);
            lua_setfield(L, -2, name);
        }
    };
    add("min", info.min);
    add("max", info.max);
    add("step", info.step);
    if (!info.choices.empty()) {
        lua_createtable(L, as<int>(info.choices.size()), 0);
        int place = 0;
        for (const auto& choice : info.choices) {
            if (info.type == CVarInfo::Type::NUMBER) {
                lua_pushnumber(L, strTo<f64>(choice).value_or(0.0));
            } else {
                pushText(L, choice);
            }
            lua_rawseti(L, -2, ++place);
        }
        lua_setfield(L, -2, "choices");
    }
    return true;
}

bool resetAll(lua_State* L) {
    for (int i = 1, count = lua_gettop(L); i <= count; ++i) {
        if (lua_type(L, i) != LUA_TSTRING) {
            continue;  // Pages of settings are lists of names, with some lines that are no CVar.
        }
        auto* const var = findVar(L, i);
        if (var == nullptr) {
            return false;
        }
        var->reset();
    }
    return true;
}

int info(lua_State* L) {
    return pushInfo(L) ? 1 : lua_error(L);
}

int reset(lua_State* L) {
    return resetAll(L) ? 0 : lua_error(L);
}

int read(lua_State* L) {
    lua_pushvalue(L, 2);
    lua_rawget(L, lua_upvalueindex(1));  // info and reset
    if (!lua_isnil(L, -1)) {
        return 1;
    }
    return pushValue(L) ? 1 : lua_error(L);
}

int write(lua_State* L) {
    return setValue(L) ? 0 : lua_error(L);
}
}  // namespace

void addCVars(Lua& lua) {
    const auto cvars = lua.createTable();
    lua_State* const L = cvars.lua_state();
    cvars.push(L);
    lua_createtable(L, 0, 3);

    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, info);
    lua_setfield(L, -2, "info");
    lua_pushcfunction(L, reset);
    lua_setfield(L, -2, "reset");
    lua_pushcclosure(L, read, 1);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, write);
    lua_setfield(L, -2, "__newindex");
    lua_pushboolean(L, 0);  // Nobody gets it, because it belongs to all scripts.
    lua_setfield(L, -2, "__metatable");

    lua_setmetatable(L, -2);
    lua_pop(L, 1);
    lua.setGlobal("cvars", cvars);
}
}  // namespace mle::lua
