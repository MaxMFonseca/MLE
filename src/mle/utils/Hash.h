#pragma once

#include <span>

#include "mle/utils/Types.h"

namespace mle {
/// XXH64: the same number on every system, and faster than reading the bytes from a disk. It tells contents apart and finds damage. It does
/// not stop somebody who wants two different ones to have the same number.
[[nodiscard]] u64 hash64(std::span<const u8> bytes, u64 seed = 0);
}  // namespace mle
