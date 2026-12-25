#include "Hash.h"

#include <array>
#include <bit>
#include <cstring>

namespace mle {
namespace {
constexpr u64 P1 = 0x9E3779B185EBCA87ULL;
constexpr u64 P2 = 0xC2B2AE3D27D4EB4FULL;
constexpr u64 P3 = 0x165667B19E3779F9ULL;
constexpr u64 P4 = 0x85EBCA77C2B2AE63ULL;
constexpr u64 P5 = 0x27D4EB2F165667C5ULL;

/// Takes the next number out of the bytes. The lowest byte comes first, as on every processor we run on.
template <typename T>
T take(std::span<const u8>& bytes) {
    static_assert(std::endian::native == std::endian::little);
    T ret{};
    std::memcpy(&ret, bytes.data(), sizeof(T));
    bytes = bytes.subspan(sizeof(T));
    return ret;
}

u64 mix(u64 lane, u64 value) {
    return std::rotl(lane + (value * P2), 31) * P1;
}
}  // namespace

u64 hash64(std::span<const u8> bytes, u64 seed) {
    const u64 size = bytes.size();
    u64 h = seed + P5;
    if (bytes.size() >= 32) {
        std::array lanes{seed + P1 + P2, seed + P2, seed, seed - P1};
        while (bytes.size() >= 32) {
            for (auto& lane : lanes) {
                lane = mix(lane, take<u64>(bytes));
            }
        }
        h = std::rotl(lanes[0], 1) + std::rotl(lanes[1], 7) + std::rotl(lanes[2], 12) + std::rotl(lanes[3], 18);
        for (const u64 lane : lanes) {
            h = ((h ^ mix(0, lane)) * P1) + P4;
        }
    }
    h += size;
    while (bytes.size() >= 8) {
        h = (std::rotl(h ^ mix(0, take<u64>(bytes)), 27) * P1) + P4;
    }
    if (bytes.size() >= 4) {
        h = (std::rotl(h ^ (take<u32>(bytes) * P1), 23) * P2) + P3;
    }
    while (!bytes.empty()) {
        h = std::rotl(h ^ (take<u8>(bytes) * P5), 11) * P1;
    }
    h = (h ^ (h >> 33U)) * P2;
    h = (h ^ (h >> 29U)) * P3;
    return h ^ (h >> 32U);
}
}  // namespace mle
