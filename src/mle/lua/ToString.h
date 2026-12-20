#pragma once

#include <spdlog/fmt/fmt.h>

#include <string>

#include "Sol.h"

namespace mle::lua {
/// The type of a value. An empty sol::object, one that no Lua state has filled, counts as nil too.
[[nodiscard]] inline sol::type typeOf(const sol::object& value) {
    return value.valid() ? value.get_type() : sol::type::nil;
}

/// A value like in a Lua file, with the keys of tables in order. MLE_VD(table) uses it too. It is for people: where a table is too large or
/// too deep, it only has "...".
[[nodiscard]] std::string toString(const sol::object& value);

/// One value in a few words, for messages: nil, 12, "text", a table, Vec2f(1, 2)
[[nodiscard]] std::string describe(const sol::object& value);
}  // namespace mle::lua

namespace fmt {
template <>
struct formatter<sol::object> : formatter<std::string> {
    template <typename FormatContext>
    auto format(const sol::object& v, FormatContext& ctx) const {
        return formatter<std::string>::format(mle::lua::toString(v), ctx);
    }
};

template <>
struct formatter<sol::table> : formatter<sol::object> {
    template <typename FormatContext>
    auto format(const sol::table& v, FormatContext& ctx) const {
        return formatter<sol::object>::format(sol::object{v}, ctx);
    }
};
}  // namespace fmt
