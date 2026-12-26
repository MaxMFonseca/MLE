#include "ToString.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ranges>
#include <utility>
#include <vector>

#include "Errors.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::lua {
namespace {
constexpr usize MAX_DEPTH = 8;
constexpr usize MAX_ENTRIES = 5000;  // Of all tables together. Things that know each other would be there again and again.
constexpr usize MAX_LINE = 100;
constexpr usize MAX_DESCRIBED_TEXT = 40;
constexpr auto CDATA = as<sol::type>(10);  // A number like 1LL. sol2 does not know this type of LuaJIT.

std::string inQuotes(std::string_view text) {
    std::string ret{'"'};
    for (const char c : text) {
        if (c == '\n') {
            ret += "\\n";
            continue;
        }
        if (c == '"' || c == '\\') {
            ret += '\\';
        }
        ret += c;
    }
    return ret + '"';
}

std::string keyToString(const sol::object& key) {
    if (typeOf(key) != sol::type::string) {
        return fmt::format("[{}]", describe(key));
    }
    const auto text = key.as<std::string>();
    const bool is_name = !text.empty() && std::isdigit(as<u8>(text[0])) == 0 && std::ranges::all_of(text, isNameChar);
    return is_name ? text : fmt::format("[{}]", inQuotes(text));
}

/// Positions, then names, then the rest.
bool comesBefore(const sol::object& a, const sol::object& b) {
    const auto rank = [](const sol::object& v) { return typeOf(v) == sol::type::number ? 0 : typeOf(v) == sol::type::string ? 1 : 2; };
    if (rank(a) != rank(b)) {
        return rank(a) < rank(b);
    }
    switch (rank(a)) {
        case 0:
            return a.as<f64>() < b.as<f64>();
        case 1:
            return a.as<std::string_view>() < b.as<std::string_view>();
        default:
            return false;
    }
}

/// `open` are the tables this one is inside of.
std::string tableToString(const sol::table& table, std::vector<const void*>& open, usize& entries_left) {
    if (open.size() == MAX_DEPTH || std::ranges::contains(open, table.pointer())) {
        return "{...}";
    }
    open.push_back(table.pointer());

    std::vector<std::pair<sol::object, sol::object>> entries;
    bool is_all = true;
    for (const auto& [key, value] : table) {
        is_all = entries_left > 0;
        if (!is_all) {
            break;
        }
        --entries_left;
        entries.emplace_back(key, value);
    }
    std::ranges::stable_sort(entries, comesBefore, &std::pair<sol::object, sol::object>::first);

    std::vector<std::string> parts;
    usize length = 0;
    bool one_line = true;
    for (const auto& [key, value] : entries) {
        const bool in_order = typeOf(key) == sol::type::number && key.as<f64>() == as<f64>(parts.size() + 1);
        auto part = in_order ? std::string{} : keyToString(key) + " = ";
        part += typeOf(value) == sol::type::table ? tableToString(value.as<sol::table>(), open, entries_left) : toString(value);
        one_line = one_line && !part.contains('\n');
        length += part.size() + 2;
        parts.push_back(std::move(part));
    }
    open.pop_back();
    if (!is_all) {
        parts.emplace_back("...");
    }

    if (parts.empty()) {
        return "{}";
    }
    if (one_line && length <= MAX_LINE) {
        return fmt::format("{{ {} }}", fmt::join(parts, ", "));
    }
    const std::string indent((open.size() + 1) * 4, ' ');
    return fmt::format("{{\n{}{},\n{}}}", indent, fmt::join(parts, ",\n" + indent), std::string_view{indent}.substr(4));
}
}  // namespace

std::string toString(const sol::object& value) {
    switch (typeOf(value)) {
        case sol::type::string:
            return inQuotes(value.as<std::string_view>());
        case sol::type::table: {
            std::vector<const void*> open;
            usize entries_left = MAX_ENTRIES;
            return tableToString(value.as<sol::table>(), open, entries_left);
        }
        case sol::type::function: {
            lua_State* const L = value.lua_state();
            lua_Debug info{};
            value.push(L);
            return lua_getinfo(L, ">S", &info) != 0 && info.linedefined > 0 ? fmt::format("function {}:{}", fileOf(info.source), info.linedefined)
                                                                            : describe(value);
        }
        default:
            return describe(value);
    }
}

std::string describe(const sol::object& value) {
    switch (typeOf(value) == CDATA ? sol::type::userdata : typeOf(value)) {
        case sol::type::none:
        case sol::type::nil:
            return "nil";
        case sol::type::boolean:
            return value.as<bool>() ? "true" : "false";
        case sol::type::number:
            return std::isnan(value.as<f64>()) ? "nan" : fmt::format("{}", value.as<f64>());
        case sol::type::string: {
            const auto text = value.as<std::string_view>();
            if (text.size() <= MAX_DESCRIBED_TEXT) {
                return inQuotes(text);
            }
            usize end = MAX_DESCRIBED_TEXT;
            while (end > 0 && (as<u8>(text[end]) & 0xC0U) == 0x80U) {  // Not in the middle of a character
                --end;
            }
            return inQuotes(text.substr(0, end)) + "...";
        }
        case sol::type::userdata: {
            lua_State* const L = value.lua_state();
            std::string text = "an object";
            value.push(L);
            if (luaL_getmetafield(L, -1, "__tostring") != 0) {
                lua_pushvalue(L, -2);
                if (lua_pcall(L, 1, 1, 0) == 0 && lua_isstring(L, -1) != 0) {
                    text = lua_tostring(L, -1);
                }
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
            return text;
        }
        default:
            return fmt::format("a {}", sol::type_name(value.lua_state(), typeOf(value)));
    }
}
}  // namespace mle::lua
