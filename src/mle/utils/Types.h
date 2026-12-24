#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "mle/math/Types.h"

namespace mle {
using usize = size_t;
using isize = ptrdiff_t;
using char32 = char32_t;  ///< One Unicode character.

using Bytes = std::vector<u8>;
using Path = std::filesystem::path;
}  // namespace mle

namespace fmt {
template <>
struct formatter<std::filesystem::path> : formatter<std::string> {
    template <typename FormatContext>
    auto format(const std::filesystem::path& v, FormatContext& ctx) const {
        const auto utf8 = v.generic_u8string();
        return formatter<std::string>::format(std::string{utf8.begin(), utf8.end()}, ctx);
    }
};
}  // namespace fmt
