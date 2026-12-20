#pragma once

#include <spdlog/fmt/fmt.h>

#include <array>
#include <bit>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>
#include <utility>

#include "mle/utils/Utils.h"

namespace mle {
/// Values from 0 up to this one have a name. For a larger enum, inside of namespace mle: template <> inline constexpr usize ENUM_LIMIT<Key> = 128;
template <typename E>
constexpr usize ENUM_LIMIT = 64;

/// True for the enums from Flags.h, where every value is one bit. MLE_FLAGS_END declares isFlagBits() next to them.
template <typename E>
constexpr bool IS_FLAG_BITS = requires(E e) { isFlagBits(e); };

namespace detail {
// Clang spells a named value "mle::Axis::X" or "(anonymous namespace)::Axis::X", and any other "(mle::Axis)7".
template <typename E, E V>
consteval std::string_view enumValueName() {
    std::string_view name = __PRETTY_FUNCTION__;
    name.remove_prefix(name.rfind("V = ") + 4);
    name.remove_suffix(1);
    const usize start = name.rfind(':') + 1;
    return name.rfind(')') + 1 > start ? "" : name.substr(start);
}

template <typename E>
constexpr E enumValueAt(usize i) {
    using T = std::underlying_type_t<E>;
    return as<E>(IS_FLAG_BITS<E> ? as<T>(T{1} << i) : as<T>(i));
}

template <typename E>
constexpr usize enumIndex(E value) {
    const auto v = as<u64>(std::to_underlying(value));
    if constexpr (IS_FLAG_BITS<E>) {
        return std::has_single_bit(v) ? as<usize>(std::countr_zero(v)) : std::numeric_limits<usize>::max();
    } else {
        return v;
    }
}

template <typename E>
constexpr auto ENUM_NAMES = []<usize... I>(std::index_sequence<I...>) {
    if constexpr (!IS_FLAG_BITS<E> && ENUM_LIMIT<E> <= std::numeric_limits<std::underlying_type_t<E>>::max()) {
        static_assert(enumValueName<E, enumValueAt<E>(ENUM_LIMIT<E>)>().empty(), "This enum is larger than its ENUM_LIMIT");
    }
    return std::array<std::string_view, sizeof...(I)>{enumValueName<E, enumValueAt<E>(I)>()...};
}(std::make_index_sequence<IS_FLAG_BITS<E> ? std::numeric_limits<std::underlying_type_t<E>>::digits : ENUM_LIMIT<E>>{});

template <typename E>
consteval bool isMleType() {
    const std::string_view name = __PRETTY_FUNCTION__;
    return name.substr(name.rfind("E = ") + 4).starts_with("mle::");
}

constexpr bool sameIgnoringCase(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? as<char>(c - 'A' + 'a') : c; };
    if (a.size() != b.size()) {
        return false;
    }
    for (usize i = 0; i < a.size(); ++i) {
        if (lower(a[i]) != lower(b[i])) {
            return false;
        }
    }
    return true;
}
}  // namespace detail

/// Name of an enum value as written in the code, or "?" when it has none.
template <typename E>
    requires std::is_enum_v<E>
[[nodiscard]] constexpr std::string_view enumName(E value) {
    const auto& names = detail::ENUM_NAMES<E>;
    const usize i = detail::enumIndex(value);
    return i < names.size() && !names[i].empty() ? names[i] : "?";
}

/// Finds an enum value by name. Upper and lower case are the same.
template <typename E>
    requires std::is_enum_v<E>
[[nodiscard]] constexpr std::optional<E> enumFrom(std::string_view name) {
    const auto& names = detail::ENUM_NAMES<E>;
    for (usize i = 0; i < names.size(); ++i) {
        if (!names[i].empty() && detail::sameIgnoringCase(names[i], name)) {
            return detail::enumValueAt<E>(i);
        }
    }
    return std::nullopt;
}
}  // namespace mle

namespace fmt {
/// Every enum of the engine prints its name.
template <typename E>
    requires(std::is_scoped_enum_v<E> && mle::detail::isMleType<E>())
struct formatter<E, char> : formatter<std::string_view> {
    template <typename FormatContext>
    auto format(E value, FormatContext& ctx) const {
        return formatter<std::string_view>::format(mle::enumName(value), ctx);
    }
};
}  // namespace fmt
