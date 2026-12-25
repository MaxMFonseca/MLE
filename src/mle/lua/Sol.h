#pragma once

#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <sol/sol.hpp>
#include <type_traits>
#include <utility>

#include "mle/math/Types2D.h"
#include "mle/utils/Color.h"

// How values go from C++ to scripts and back. sol2 finds all of this by itself, so everybody includes this file and never sol.hpp alone.

namespace mle::lua::detail {
template <typename T>
concept Container = std::same_as<T, std::remove_cvref_t<T>> && sol::is_container_v<T>;
}  // namespace mle::lua::detail

// Scripts get copies of these. A reference to a member or to a local variable of C++ would be read long after that one is gone.
template <glm::length_t N, typename T>
struct sol::is_value_semantic_for_function<glm::vec<N, T>&> : std::true_type {};
template <typename T>
struct sol::is_value_semantic_for_function<mle::Rect<T>&> : std::true_type {};
template <>
struct sol::is_value_semantic_for_function<mle::Color&> : std::true_type {};
template <mle::lua::detail::Container T>
struct sol::is_value_semantic_for_function<T&> : std::true_type {};

// NOLINTBEGIN(readability-identifier-naming) sol2 looks for these names.
namespace sol {
/// Lists and maps become tables with copies of the values. The objects that sol2 would make of them trust the positions and the loops of scripts.
template <mle::lua::detail::Container T>
int sol_lua_push(types<T> /*type*/, lua_State* L, const T& values) {
    lua_newtable(L);
    int size = 0;
    for (const auto& value : values) {
        if constexpr (requires { typename T::mapped_type; }) {
            stack::push(L, value.first);
            stack::push(L, value.second);
            lua_rawset(L, -3);
        } else {
            stack::push(L, value);
            lua_rawseti(L, -2, ++size);
        }
    }
    return 1;
}

template <mle::lua::detail::Container T>
T sol_lua_get(types<T> /*type*/, lua_State* L, int index, stack::record& tracking) {
    return stack::unqualified_getter<as_table_t<T>>::get(L, index, tracking);
}

// The checks in front of every call of a C++ function. Those of sol2 let some wrong arguments through, and nobody hears about them.

/// Looks at all values of a list or a map, because an error in the middle of reading it would leave a part of it behind.
template <mle::lua::detail::Container T, typename Handler>
bool sol_lua_check(types<T> /*type*/, lua_State* L, int index, Handler&& handler, stack::record& tracking) {
    tracking.use(1);
    const int top = lua_gettop(L);
    const int table = lua_absindex(L, index);
    bool ok = lua_istable(L, table);
    std::size_t count = 0;
    lua_pushnil(L);
    for (; ok && lua_next(L, table) != 0; lua_pop(L, 1)) {
        if constexpr (requires { typename T::mapped_type; }) {
            ok = stack::check<typename T::key_type>(L, -2, &no_panic) && stack::check<typename T::mapped_type>(L, -1, &no_panic);
        } else {
            ok = lua_type(L, -2) == LUA_TNUMBER && stack::check<typename T::value_type>(L, -1, &no_panic);
            ++count;
        }
    }
    lua_settop(L, top);
    ok = ok && (count == 0 || count == lua_objlen(L, table));  // Without gaps
    if (!ok) {
        std::forward<Handler>(handler)(L, index, type::table, type_of(L, index), "");
    }
    return ok;
}

/// A wrong value for an optional argument is a mistake too, and not the same as no value.
template <typename T, typename Handler>
    requires meta::is_optional_v<T>
bool sol_lua_check(types<T> /*type*/, lua_State* L, int index, Handler&& handler, stack::record& tracking) {
    if (lua_isnoneornil(L, index)) {
        tracking.use(lua_isnone(L, index) ? 0 : 1);
        return true;
    }
    return stack::check<typename T::value_type>(L, index, std::forward<Handler>(handler), tracking);
}

/// Whole numbers have to fit. Otherwise 300 would be 44 in a u8. This has no effect on types with 64 bits, because sol.hpp uses them itself.
template <std::integral T, typename Handler>
    requires(!std::same_as<T, bool> && sizeof(T) < 8)
bool sol_lua_check(types<T> /*type*/, lua_State* L, int index, Handler&& handler, stack::record& tracking) {
    const lua_Number n = lua_tonumber(L, index);
    if (n < static_cast<lua_Number>(std::numeric_limits<T>::min()) || n > static_cast<lua_Number>(std::numeric_limits<T>::max())) {
        tracking.use(1);
        std::forward<Handler>(handler)(L, index, type::number, type_of(L, index), "");
        return false;
    }
    return stack::unqualified_checker<T, type::number>::check(L, index, std::forward<Handler>(handler), tracking);
}
}  // namespace sol
// NOLINTEND(readability-identifier-naming)
