#include "Format.h"

#include <algorithm>
#include <array>
#include <bit>

#include "mle/utils/Utils.h"

namespace mle {
namespace {
constexpr auto TABLE = [] {
    using enum vk::Format;
    std::array<FmtInfo, FMT_COUNT> ret;
    const auto set = [&ret](Fmt format, const FmtInfo& info) { ret.at(std::to_underlying(format)) = info; };
    set(Fmt::R8, {.vk = eR8Unorm, .block_bytes = 1});
    set(Fmt::RG8, {.vk = eR8G8Unorm, .block_bytes = 2});
    set(Fmt::RGBA8, {.vk = eR8G8B8A8Unorm, .block_bytes = 4});
    set(Fmt::RGBA8_SRGB, {.vk = eR8G8B8A8Srgb, .block_bytes = 4, .srgb = true});
    set(Fmt::BGRA8, {.vk = eB8G8R8A8Unorm, .block_bytes = 4});
    set(Fmt::BGRA8_SRGB, {.vk = eB8G8R8A8Srgb, .block_bytes = 4, .srgb = true});
    set(Fmt::A2B10G10R10, {.vk = eA2B10G10R10UnormPack32, .block_bytes = 4});
    set(Fmt::R11G11B10F, {.vk = eB10G11R11UfloatPack32, .block_bytes = 4});

    set(Fmt::R16_UINT, {.vk = eR16Uint, .block_bytes = 2, .integer = true});
    set(Fmt::RG16_UINT, {.vk = eR16G16Uint, .block_bytes = 4, .integer = true});
    set(Fmt::RGBA16_UINT, {.vk = eR16G16B16A16Uint, .block_bytes = 8, .integer = true});
    set(Fmt::R32_UINT, {.vk = eR32Uint, .block_bytes = 4, .integer = true});
    set(Fmt::RG32_UINT, {.vk = eR32G32Uint, .block_bytes = 8, .integer = true});
    set(Fmt::RGBA32_UINT, {.vk = eR32G32B32A32Uint, .block_bytes = 16, .integer = true});

    set(Fmt::R16F, {.vk = eR16Sfloat, .block_bytes = 2});
    set(Fmt::RG16F, {.vk = eR16G16Sfloat, .block_bytes = 4});
    set(Fmt::RGBA16F, {.vk = eR16G16B16A16Sfloat, .block_bytes = 8});
    set(Fmt::R32F, {.vk = eR32Sfloat, .block_bytes = 4});
    set(Fmt::RG32F, {.vk = eR32G32Sfloat, .block_bytes = 8});
    set(Fmt::RGBA32F, {.vk = eR32G32B32A32Sfloat, .block_bytes = 16});

    set(Fmt::D32F, {.vk = eD32Sfloat, .block_bytes = 4, .aspect = vk::ImageAspectFlagBits::eDepth});

    set(Fmt::BC4, {.vk = eBc4UnormBlock, .block_bytes = 8, .block_size = 4});
    set(Fmt::BC5, {.vk = eBc5UnormBlock, .block_bytes = 16, .block_size = 4});
    set(Fmt::BC7, {.vk = eBc7UnormBlock, .block_bytes = 16, .block_size = 4});
    set(Fmt::BC7_SRGB, {.vk = eBc7SrgbBlock, .block_bytes = 16, .block_size = 4, .srgb = true});
    return ret;
}();
static_assert(std::ranges::count(TABLE, 0U, &FmtInfo::block_bytes) == 1, "a format is missing in the table");
}  // namespace

const FmtInfo& fmtInfo(Fmt format) {
    return TABLE.at(std::to_underlying(format));
}

vec2u mipExtent(vec2u extent, u32 mip) {
    return {std::max(extent.x >> mip, 1U), std::max(extent.y >> mip, 1U)};
}

u32 mipCount(vec2u extent) {
    return as<u32>(std::bit_width(std::max(extent.x, extent.y)));
}

u64 imageBytes(Fmt format, vec2u extent, u32 mips, u32 layers) {
    const auto& info = fmtInfo(format);
    u64 ret = 0;
    for (u32 mip = 0; mip < mips; ++mip) {
        const vec2u size = mipExtent(extent, mip);
        const u64 blocks_x = (size.x + info.block_size - 1) / info.block_size;
        const u64 blocks_y = (size.y + info.block_size - 1) / info.block_size;
        ret += blocks_x * blocks_y * info.block_bytes * layers;
    }
    return ret;
}
}  // namespace mle
