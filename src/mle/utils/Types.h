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

/// With / on every system. A name on Windows may be no valid Unicode, and then it gets U+FFFD, the usual question mark, in the broken places.
std::string toText(const Path& path);
}  // namespace mle

namespace fmt {
template <>
struct formatter<mle::Path> : formatter<std::string> {
    template <typename FormatContext>
    auto format(const mle::Path& v, FormatContext& ctx) const {
        return formatter<std::string>::format(mle::toText(v), ctx);
    }
};
}  // namespace fmt
