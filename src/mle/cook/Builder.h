#pragma once

#include <array>
#include <map>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "Cook.h"

namespace mle::cook {
/// The first bytes of a cooked file. Behind them are KIND_VERSIONS, the sources and the parts as an Archive, and then the data of the parts.
struct Header {
    std::array<char, 4> magic{'M', 'L', 'E', 'C'};
    u32 version = 1;  // Of this struct and of what comes right behind it
    u64 source_hash = 0;
    u64 content_hash = 0;  // Of the front, with a zero here. The front has the hashes of all parts.
    u64 size = 0;          // Of the whole file
    u32 front_size = 0;    // With this header
    u32 quality = 0;
};
static_assert(sizeof(Header) == 40);

/// Every array in a file begins at a multiple of this.
constexpr usize ALIGNMENT = 16;
constexpr u64 aligned(u64 offset) {
    return (offset + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
}

/// Of a part
u64 hashOf(const PartInfo& info, std::span<const u8> data);
/// Of a front: the header, and what is between it and the data
u64 hashOf(Header header, std::span<const u8> behind_header);

/// Puts an array at the end of the data of a part, as File expects it.
template <typename T>
void append(Bytes& data, const std::vector<T>& array) {
    static_assert(std::is_trivially_copyable_v<T>);
    data.resize(as<usize>(aligned(data.size())));
    const auto* const begin = rAs<const u8*>(array.data());
    data.insert(data.end(), begin, begin + (array.size() * sizeof(T)));
}

/// Collects the parts of a file.
class Builder final {
  public:
    /// Returns the number of the part. When there is one of this kind with the same name already, it is called "Walk.2".
    u32 add(std::string name, PartInfo info, Bytes data = {});
    [[nodiscard]] std::span<const Part> parts() const { return parts_; }

    /// With `share`, the data of all pictures goes there and not into the file.
    Bytes finish(u64 source_hash, Quality quality, const std::vector<File::Source>& sources, const ShareFn& share = {});

  private:
    std::vector<Part> parts_;
    std::vector<Bytes> data_;                               // Of each part
    std::map<std::pair<usize, std::string>, int> numbers_;  // The last one behind each name of a kind
};
}  // namespace mle::cook
