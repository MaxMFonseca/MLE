#pragma once

#include <charconv>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"

namespace mle {
/// Text that is written in the code. The compiler refuses anything else, so the address is enough to know it again.
struct Literal {
    const char* text;
    // Reading the text is what refuses a buffer or nullptr.
    consteval Literal(const char* t) :  // NOLINT(google-explicit-constructor)
        text(std::string_view{t}.data()) {}
};

/// Text to a number. The whole text has to be the number. Too large or small is OUT_OF_RANGE.
template <typename T>
Expected<T> strTo(std::string_view s) {
    T value{};
    const auto* end = s.data() + s.size();
    const auto [ptr, ec] = std::from_chars(s.data(), end, value);
    if (ec == std::errc::result_out_of_range) {
        return std::unexpected(Result::OUT_OF_RANGE);
    }
    if (ec != std::errc{} || ptr != end) {
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    return value;
}

[[nodiscard]] std::vector<std::string_view> split(std::string_view s, char delim, bool keep_empty = true);

/// Only A to Z.
std::string toLower(std::string_view s);

/// True when the letters of the query are in the text in the same order: "hwd" finds "Hello World". Upper and lower case are the same in
/// Latin, Greek and Cyrillic.
bool partialWordMatch(std::string_view text, std::string_view query);
std::vector<std::string> searchPartialWords(const std::vector<std::string>& items, std::string_view query);

/// The option somebody meant who mistyped it, or an empty text when none is close: "raduis" finds "radius".
std::string_view closestMatch(std::string_view word, std::span<const std::string> options);

// Text that is not valid Unicode gets U+FFFD, the usual question mark, in the broken places.
/// Reads the character at i and moves i behind it.
char32 nextChar(std::string_view s, usize& i);
std::string toUtf8(std::u32string_view s);
std::u32string toUtf32(std::string_view s);

bool isSpace(char c);

/// a-z, A-Z, 0-9 and _, in every language setting
constexpr bool isNameChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
/// Something like "game_2": letters, digits and _, at least one of them.
bool isName(std::string_view s);

std::string_view trim(std::string_view s);

/// A line of a settings file: name = value
struct SettingLine {
    usize line = 0;
    std::string_view name;   ///< Empty when the line is something else.
    std::string_view value;  ///< Or the whole line then.
};
/// Without empty lines and those that start with #. The texts point into `text`.
[[nodiscard]] std::vector<SettingLine> parseSettings(std::string_view text);

/// "42 px" becomes 42 and "px". Without a number it is 0 and the whole text.
std::pair<f32, std::string_view> splitNumSuffix(std::string_view s);

/// 1536 becomes "2 KB" and 1572864 "1.5 MB".
std::string bytesToString(u64 bytes);

template <typename... CString>
constexpr bool matchAny(std::string_view str, CString... cs) {
    static_assert((std::is_convertible_v<CString, const char*> && ...), "All arguments must be const char* or convertible.");
    return ((str == cs) || ...);
}
}  // namespace mle
