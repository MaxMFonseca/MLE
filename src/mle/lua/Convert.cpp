#include "Convert.h"

#include <algorithm>
#include <cmath>
#include <ranges>

#include "KeyIndex.h"
#include "Lua.h"
#include "mle/core/Files.h"
#include "mle/utils/String.h"

namespace mle::lua {
sol::object valueAt(sol::object value, std::string_view path) {
    for (const auto& name : splitPath(path)) {
        if (typeOf(value) != sol::type::table) {
            return {};
        }
        const auto table = value.as<sol::table>();
        const auto position_r = strTo<int>(name.starts_with('[') ? std::string_view{name}.substr(1, name.size() - 2) : "");
        value = position_r ? table.raw_get<sol::object>(*position_r) : table.raw_get<sol::object>(name);
    }
    return value;
}
}  // namespace mle::lua

namespace mle::lua::detail {
namespace {
/// "x, y or z"
std::string listNames(const std::vector<std::string>& names) {
    if (names.size() < 2) {
        return fmt::format("{}", fmt::join(names, ""));
    }
    return fmt::format("{} or {}", fmt::join(names.begin(), names.end() - 1, ", "), names.back());
}
}  // namespace

std::unexpected<std::string> expectedGot(std::string_view expected, const sol::object& got) {
    return std::unexpected(fmt::format("expected {}, got {}", expected, describe(got)));
}

std::string suggest(std::string_view typed, std::span<const std::string> options) {
    const auto match = closestMatch(typed, options);
    return match.empty() ? std::string{} : fmt::format(", did you mean \"{}\"?", match);
}

Converted<f64> toNumber(const sol::object& v, NumberType type) {
    const std::string_view what = type.whole ? "a whole number" : "a number";
    if (typeOf(v) != sol::type::number) {
        return expectedGot(what, v);
    }
    const f64 n = v.as<f64>();
    if (std::isnan(n) || (type.whole && n != std::floor(n))) {
        return expectedGot(what, v);
    }
    const bool infinite = !type.whole && std::isinf(n);
    if (!infinite && (n < type.min || n > type.max)) {
        return expectedGot(fmt::format("{} from {} to {}", what, type.min, type.max), v);
    }
    return n;
}

Converted<std::array<f64, 4>> toNumbers(const sol::object& v, std::span<const char* const> names, NumberType type) {
    std::array<f64, 4> ret{};
    if (typeOf(v) == sol::type::number) {
        const auto n_r = toNumber(v, type);
        if (!n_r) {
            return std::unexpected(n_r.error());
        }
        ret.fill(*n_r);
        return ret;
    }

    const auto expected = [&] { return fmt::format("{{{}}}", fmt::join(names, ", ")); };
    if (typeOf(v) != sol::type::table) {
        return expectedGot(expected(), v);
    }
    const auto table = v.as<sol::table>();
    const bool named = !table.raw_get<sol::object>(1).valid();
    for (usize i = 0; i < names.size(); ++i) {
        const auto n_r = toNumber(named ? table.raw_get<sol::object>(names[i]) : table.raw_get<sol::object>(i + 1), type);
        if (!n_r) {
            return std::unexpected(fmt::format("{} of {}: {}", names[i], expected(), n_r.error()));
        }
        ret.at(i) = *n_r;
    }
    usize count = 0;
    for (const auto& _ : table) {  // Never give this iterator to the standard library. A copy of it takes values from the stack of Lua twice.
        ++count;
    }
    if (count != names.size()) {
        return std::unexpected(fmt::format("expected {}, got {} values", expected(), count));
    }
    return ret;
}

Converted<Color> toColor(const sol::object& v) {
    switch (typeOf(v)) {
        case sol::type::string: {
            const auto text = v.as<std::string>();
            if (const auto color_r = Color::parse(text); color_r.has_value()) {
                return *color_r;
            }
            std::vector<std::string> names;
            if (const auto colors = Lua::of(v.lua_state()).getGlobal("Colors"); typeOf(colors) == sol::type::table) {
                if (const auto color = colors.as<sol::table>().raw_get<sol::object>(text); isObject<Color>(color)) {
                    return color.as<Color>();
                }
                for (const auto& [name, _] : colors.as<sol::table>()) {
                    if (typeOf(name) == sol::type::string) {
                        names.push_back(name.as<std::string>());
                    }
                }
            }
            return std::unexpected(fmt::format("expected a color like \"#FF8800\" or a name from Colors, got {}{}", describe(v), suggest(text, names)));
        }
        case sol::type::table: {
            const auto table = v.as<sol::table>();
            const bool named = !table.raw_get<sol::object>(1).valid();
            const bool has_alpha = table.raw_get<sol::object>(named ? sol::make_object(v.lua_state(), "a") : sol::make_object(v.lua_state(), 4)).valid();
            static constexpr std::array<const char*, 4> NAMES{"r", "g", "b", "a"};
            return toNumbers(v, std::span{NAMES}.first(has_alpha ? 4 : 3), {.min = 0.0, .max = 1.0}).transform([&](const auto& n) {
                return Color{as<f32>(n[0]), as<f32>(n[1]), as<f32>(n[2]), has_alpha ? as<f32>(n[3]) : 1.0F};
            });
        }
        default:
            return isObject<Color>(v) ? Converted<Color>{v.as<Color>()} : expectedGot("a color", v);
    }
}

Converted<FileName> toFileName(const sol::object& v) {
    if (typeOf(v) != sol::type::string) {
        return expectedGot("the name of a file", v);
    }
    FileName ret{v.as<std::string>()};
    if (!Files::i().has(ret.file())) {
        return std::unexpected(Files::i().whyMissing(ret.file()));
    }
    return ret;
}

Converted<usize> toEnumIndex(const sol::object& v, std::span<const std::string_view> names) {
    const auto text = typeOf(v) == sol::type::string ? v.as<std::string>() : std::string{};
    std::vector<std::string> options;
    for (usize i = 0; i < names.size(); ++i) {
        if (names[i].empty()) {
            continue;
        }
        if (mle::detail::sameIgnoringCase(names[i], text)) {
            return i;
        }
        options.push_back(toLower(names[i]));
    }

    constexpr usize MAX_LISTED = 12;
    const auto suggestion = suggest(text, options);
    if (options.size() <= MAX_LISTED || suggestion.empty()) {
        return expectedGot(listNames(options), v);
    }
    return std::unexpected(fmt::format("expected one of {} names, got {}{}", options.size(), describe(v), suggestion));
}

Converted<usize> toListSize(const sol::object& v) {
    if (typeOf(v) != sol::type::table) {
        return expectedGot("a list", v);
    }
    const auto table = v.as<sol::table>();
    usize count = 0;
    for (const auto& [key, _] : table) {
        if (typeOf(key) != sol::type::number) {
            return std::unexpected(fmt::format("expected a list, got a table with the key {}", describe(key)));
        }
        ++count;
    }
    for (usize i = 1; i <= count; ++i) {
        if (!table.raw_get<sol::object>(i).valid()) {
            return std::unexpected(fmt::format("expected a list without gaps, [{}] is missing", i));
        }
    }
    return count;
}
}  // namespace mle::lua::detail
