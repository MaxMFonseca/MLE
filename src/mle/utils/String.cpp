#include "String.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

#include "mle/utils/Utils.h"

namespace mle {
namespace {
constexpr char32 BROKEN_CHAR = 0xFFFD;

/// Decodes the character at i and moves i behind it.
char32 nextChar(std::string_view s, usize& i) {
    const auto first = as<u8>(s[i++]);
    if (first < 0x80) {
        return first;
    }

    // The first byte tells how many follow. It also limits the second one, which excludes everything Unicode forbids:
    // characters written longer than needed, halves of a UTF-16 pair, and numbers above 0x10FFFF.
    u32 more = 0;
    char32 cp = 0;
    u8 low = 0x80;
    u8 high = 0xBF;
    if (first >= 0xC2 && first <= 0xDF) {
        more = 1;
        cp = first & 0x1FU;
    } else if (first >= 0xE0 && first <= 0xEF) {
        more = 2;
        cp = first & 0x0FU;
        low = first == 0xE0 ? 0xA0 : low;
        high = first == 0xED ? 0x9F : high;
    } else if (first >= 0xF0 && first <= 0xF4) {
        more = 3;
        cp = first & 0x07U;
        low = first == 0xF0 ? 0x90 : low;
        high = first == 0xF4 ? 0x8F : high;
    } else {
        return BROKEN_CHAR;
    }

    for (; more > 0; --more) {
        if (i == s.size() || as<u8>(s[i]) < low || as<u8>(s[i]) > high) {
            return BROKEN_CHAR;
        }
        cp = (cp << 6U) | (as<u8>(s[i]) & 0x3FU);
        ++i;
        low = 0x80;
        high = 0xBF;
    }
    return cp;
}

/// How many letters are missing, too many, wrong or swapped with the next one.
usize countTypos(std::string_view a, std::string_view b) {
    std::vector<usize> row(b.size() + 1);
    std::vector<usize> above(b.size() + 1);
    std::vector<usize> two_above(b.size() + 1);
    std::iota(above.begin(), above.end(), 0U);
    for (usize i = 1; i <= a.size(); ++i) {
        row[0] = i;
        for (usize j = 1; j <= b.size(); ++j) {
            row[j] = std::min({above[j] + 1, row[j - 1] + 1, above[j - 1] + (a[i - 1] == b[j - 1] ? 0U : 1U)});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                row[j] = std::min(row[j], two_above[j - 2] + 1);
            }
        }
        std::swap(two_above, above);
        std::swap(above, row);
    }
    return above[b.size()];
}

// std::tolower() depends on the language settings of the process and can break UTF-8.
char lower(char c) {
    return c >= 'A' && c <= 'Z' ? as<char>(c + ('a' - 'A')) : c;
}
}  // namespace

std::vector<std::string_view> split(std::string_view s, char delim, bool keep_empty) {
    std::vector<std::string_view> ret;
    while (true) {
        const usize end = std::min(s.find(delim), s.size());
        if (keep_empty || end > 0) {
            ret.push_back(s.substr(0, end));
        }
        if (end == s.size()) {
            return ret;
        }
        s.remove_prefix(end + 1);
    }
}

std::string toLower(std::string_view s) {
    std::string result{s};
    std::ranges::transform(result, result.begin(), lower);
    return result;
}

bool partialWordMatch(std::string_view text, std::string_view query) {
    for (const char c : text) {
        if (!query.empty() && lower(c) == lower(query.front())) {
            query.remove_prefix(1);
        }
    }
    return query.empty();
}

std::vector<std::string> searchPartialWords(const std::vector<std::string>& items, std::string_view query) {
    std::vector<std::string> matches;
    for (const std::string& item : items) {
        if (partialWordMatch(item, query)) {
            matches.push_back(item);
        }
    }
    return matches;
}

std::string_view closestMatch(std::string_view word, std::span<const std::string> options) {
    const auto typed = toLower(word);
    std::string_view closest;
    usize typos = (word.size() / 3) + 1;  // One letter in three may be wrong.
    for (const auto& option : options) {
        const usize too_many = std::max(word.size(), option.size()) - std::min(word.size(), option.size());
        if (too_many >= typos) {
            continue;  // Counting takes long for a long text.
        }
        const usize n = countTypos(typed, toLower(option));
        if (n < typos) {
            typos = n;
            closest = option;
        }
    }
    return closest;
}

std::string toUtf8(std::u32string_view s) {
    std::string result;
    result.reserve(s.size());
    for (char32 cp : s) {
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            cp = BROKEN_CHAR;
        }
        const auto tail = [cp](u32 shift) { return as<char>(0x80U | ((cp >> shift) & 0x3FU)); };
        if (cp < 0x80) {
            result += as<char>(cp);
        } else if (cp < 0x800) {
            result += {as<char>(0xC0U | (cp >> 6U)), tail(0)};
        } else if (cp < 0x10000) {
            result += {as<char>(0xE0U | (cp >> 12U)), tail(6), tail(0)};
        } else {
            result += {as<char>(0xF0U | (cp >> 18U)), tail(12), tail(6), tail(0)};
        }
    }
    return result;
}

std::u32string toUtf32(std::string_view s) {
    std::u32string result;
    result.reserve(s.size());
    for (usize i = 0; i < s.size();) {
        result += nextChar(s, i);
    }
    return result;
}

bool isSpace(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

bool isName(std::string_view s) {
    return !s.empty() && std::ranges::all_of(s, isNameChar);
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && isSpace(s.front())) {
        s.remove_prefix(1);
    }
    while (!s.empty() && isSpace(s.back())) {
        s.remove_suffix(1);
    }
    return s;
}

std::vector<SettingLine> parseSettings(std::string_view text) {
    text.remove_prefix(text.starts_with("\xEF\xBB\xBF") ? 3 : 0);  // Some editors on Windows start a file with this.
    std::vector<SettingLine> ret;
    usize number = 0;
    for (const auto raw_line : split(text, '\n')) {
        ++number;
        const auto line = trim(raw_line);
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const auto eq = line.find('=');
        const auto name = eq == std::string_view::npos ? std::string_view{} : trim(line.substr(0, eq));
        ret.push_back({.line = number, .name = name, .value = name.empty() ? line : trim(line.substr(eq + 1))});
    }
    return ret;
}

std::pair<f32, std::string_view> splitNumSuffix(std::string_view s) {
    s = trim(s);
    const auto number = s.starts_with('+') ? s.substr(1) : s;
    f32 value = 0.0F;
    const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), value);
    if (ec != std::errc{} || !std::isfinite(value)) {  // "info" starts with infinity
        return {0.0F, s};
    }
    return {value, trim(number.substr(as<usize>(end - number.data())))};
}

std::string bytesToString(u64 bytes) {
    constexpr std::array UNITS{"B", "KB", "MB", "GB", "TB"};
    auto v = as<f64>(bytes);
    usize unit = 0;
    for (; v >= 1024.0 && unit + 1 < UNITS.size(); ++unit) {
        v /= 1024.0;
    }
    return fmt::format("{:.{}f} {}", v, unit < 2 ? 0 : 1, UNITS.at(unit));
}
}  // namespace mle
