#pragma once

#include <array>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "Sol.h"
#include "ToString.h"
#include "mle/core/FileName.h"
#include "mle/math/Types2D.h"
#include "mle/utils/Color.h"
#include "mle/utils/Enum.h"

namespace mle::lua {
class Fn;

/// The value at a path like "weapon.bow.attacks[2]", or nothing.
[[nodiscard]] sol::object valueAt(sol::object value, std::string_view path);

namespace detail {
template <typename T>
constexpr usize VEC_SIZE = 0;
template <glm::length_t N, typename T>
constexpr usize VEC_SIZE<glm::vec<N, T>> = N;

template <typename T>
constexpr bool IS_RECT = false;
template <typename T>
constexpr bool IS_RECT<Rect<T>> = true;

template <typename T>
constexpr bool IS_LIST = false;
template <typename T>
constexpr bool IS_LIST<std::vector<T>> = true;

template <typename T>
constexpr bool IS_OPTIONAL = false;
template <typename T>
constexpr bool IS_OPTIONAL<std::optional<T>> = true;

template <typename T>
using Converted = std::expected<T, std::string>;

/// "Stopwatch" for mle::Stopwatch*
template <typename T>
consteval std::string_view typeName() {
    std::string_view name = __PRETTY_FUNCTION__;
    name.remove_prefix(name.rfind("T = ") + 4);
    constexpr std::string_view NO_NAME = "(anonymous namespace)::";
    name.remove_prefix(name.contains(NO_NAME) ? name.rfind(NO_NAME) + NO_NAME.size() : 0);
    name = name.substr(0, name.find_first_of(" *&]"));
    return name.substr(name.rfind(':') + 1);
}

std::unexpected<std::string> expectedGot(std::string_view expected, const sol::object& got);
/// The end of a message: , did you mean "radius"? Or nothing.
std::string suggest(std::string_view typed, std::span<const std::string> options);

template <typename T>
bool isObject(const sol::object& v) {
    return typeOf(v) == sol::type::userdata && v.is<T>();
}

/// A value from a coroutine refers to that coroutine, which may be gone when somebody uses the value.
inline sol::object keepable(const sol::object& v) {
    return v.valid() ? sol::object{sol::main_object{v}} : sol::object{};
}

/// What fits into a C++ number.
struct NumberType {
    bool whole = false;
    f64 min = 0;
    f64 max = 0;

    template <typename T>
    static constexpr NumberType of() {
        using Limits = std::numeric_limits<T>;
        if constexpr (sizeof(T) == 8 && std::is_integral_v<T>) {
            // Lua numbers are f64. Beyond this they skip some whole numbers.
            constexpr f64 EXACT = 9007199254740992.0;
            return {.whole = true, .min = std::is_signed_v<T> ? -EXACT : 0.0, .max = EXACT};
        } else {
            return {.whole = std::is_integral_v<T>, .min = static_cast<f64>(Limits::lowest()), .max = static_cast<f64>(Limits::max())};
        }
    }
};
Converted<f64> toNumber(const sol::object& v, NumberType type);
/// One number per name. They come from {1, 2} or {x = 1, y = 2}, or are all the same.
Converted<std::array<f64, 4>> toNumbers(const sol::object& v, std::span<const char* const> names, NumberType type);

Converted<Color> toColor(const sol::object& v);
Converted<FileName> toFileName(const sol::object& v);
Converted<usize> toEnumIndex(const sol::object& v, std::span<const std::string_view> names);
/// How many values are in the list, or why it is none.
Converted<usize> toListSize(const sol::object& v);
template <typename T>
Converted<std::vector<T>> toList(const sol::object& v);
}  // namespace detail

/// A value of a Lua file as a T, or what is wrong with it: expected a number, got "12"
///
///   bool, numbers     Whole numbers have to be whole and fit into T.
///   std::string
///   enums             By name. Upper and lower case are the same.
///   vec2f ... vec4i   {1, 2}, {x = 1, y = 2}, a Vec2f, or one number for all of them.
///   Rectf, Recti      {x, y, width, height}, with or without these names, or a Rectf.
///   Color             "#RRGGBB", "#RRGGBBAA", the name of one in Colors, {r, g, b, a} from 0 to 1, or a Color.
///   FileName          "weapons/bow.glb#string". The file has to be there.
///   std::vector<T>    A list.
///   std::optional<T>  Empty for nil.
///   lua::Fn, sol::table, sol::object
///   Your own types    With static std::expected<T, std::string> fromLua(const sol::object& v), for example 1 or { 0.9, 1.1 } for a range.
///   everything else   A C++ object that Lua got from the engine or the game. T* does not copy it.
template <typename T>
detail::Converted<T> to(const sol::object& v) {  // NOLINT(readability-function-cognitive-complexity): one branch for each type
    if constexpr (std::is_same_v<T, sol::object>) {
        return detail::keepable(v);
    } else if constexpr (std::is_same_v<T, bool>) {
        return typeOf(v) == sol::type::boolean ? detail::Converted<T>{v.as<bool>()} : detail::expectedGot("true or false", v);
    } else if constexpr (std::is_same_v<T, std::string>) {
        return typeOf(v) == sol::type::string ? detail::Converted<T>{v.as<std::string>()} : detail::expectedGot("a text", v);
    } else if constexpr (std::is_same_v<T, sol::table>) {
        return typeOf(v) == sol::type::table ? detail::Converted<T>{detail::keepable(v).as<sol::table>()} : detail::expectedGot("a table", v);
    } else if constexpr (std::is_same_v<T, Fn>) {
        return typeOf(v) == sol::type::function ? detail::Converted<T>{T{v}} : detail::expectedGot("a function", v);
    } else if constexpr (std::is_same_v<T, Color>) {
        return detail::toColor(v);
    } else if constexpr (std::is_same_v<T, FileName>) {
        return detail::toFileName(v);
    } else if constexpr (std::is_arithmetic_v<T>) {
        return detail::toNumber(v, detail::NumberType::of<T>()).transform([](f64 n) { return static_cast<T>(n); });
    } else if constexpr (std::is_enum_v<T>) {
        return detail::toEnumIndex(v, mle::detail::ENUM_NAMES<T>).transform([](usize i) { return mle::detail::enumValueAt<T>(i); });
    } else if constexpr (detail::VEC_SIZE<T> != 0) {
        if (detail::isObject<T>(v)) {
            return v.as<T>();
        }
        static constexpr std::array<const char*, 4> NAMES{"x", "y", "z", "w"};
        return detail::toNumbers(v, std::span{NAMES}.first(detail::VEC_SIZE<T>), detail::NumberType::of<typename T::value_type>()).transform([](const auto& n) {
            T ret{};
            for (usize i = 0; i < detail::VEC_SIZE<T>; ++i) {
                ret[static_cast<glm::length_t>(i)] = static_cast<typename T::value_type>(n[i]);
            }
            return ret;
        });
    } else if constexpr (detail::IS_RECT<T>) {
        if (detail::isObject<T>(v)) {
            return v.as<T>();
        }
        static constexpr std::array<const char*, 4> NAMES{"x", "y", "width", "height"};
        using N = decltype(T{}.width());
        return detail::toNumbers(v, NAMES, detail::NumberType::of<N>()).transform([](const auto& n) {
            return T{static_cast<N>(n[0]), static_cast<N>(n[1]), static_cast<N>(n[2]), static_cast<N>(n[3])};
        });
    } else if constexpr (detail::IS_OPTIONAL<T>) {
        if (!v.valid()) {
            return T{};
        }
        return to<typename T::value_type>(v).transform([](auto&& inner) { return T{std::forward<decltype(inner)>(inner)}; });
    } else if constexpr (detail::IS_LIST<T>) {
        return detail::toList<typename T::value_type>(v);
    } else if constexpr (requires { T::fromLua(v); }) {
        return T::fromLua(v);
    } else {
        static_assert(!requires { typename T::value_type; }, "Of the containers, Lua files only have std::vector, std::optional and maps with names");
        return detail::isObject<T>(v) ? detail::Converted<T>{v.as<T>()} : detail::expectedGot(fmt::format("a {}", detail::typeName<T>()), v);
    }
}

template <typename T>
detail::Converted<std::vector<T>> detail::toList(const sol::object& v) {
    const auto size_r = toListSize(v);
    if (!size_r) {
        return std::unexpected(size_r.error());
    }
    std::vector<T> ret;
    ret.reserve(*size_r);
    const auto table = v.as<sol::table>();
    for (usize i = 1; i <= *size_r; ++i) {
        auto element_r = to<T>(table.raw_get<sol::object>(i));
        if (!element_r) {
            return std::unexpected(fmt::format("[{}]: {}", i, element_r.error()));
        }
        ret.push_back(std::move(*element_r));
    }
    return ret;
}
}  // namespace mle::lua
