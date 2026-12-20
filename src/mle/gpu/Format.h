#pragma once

#include "Vulkan.h"
#include "mle/utils/Enum.h"

namespace mle {
/// All pixel formats of the engine. Numbers without a letter behind them go from 0 to 1, F is a float.
///
/// This works on every card the engine runs on:
/// - Reading in shaders: all. With linear filtering: all except UINT and R32F, RG32F, RGBA32F.
/// - Drawing: all except BC. With blending: those that can be filtered.
/// - Writing in compute shaders: all except BC, sRGB, BGRA8 and D32F.
enum class Fmt : u8 {
    UNDEFINED,

    R8,
    RG8,
    RGBA8,
    RGBA8_SRGB,
    BGRA8,  ///< Like RGBA8, for windows that want it.
    BGRA8_SRGB,
    A2B10G10R10,  ///< 4 bytes, red in the lowest 10 bits.
    R11G11B10F,   ///< 4 bytes for HDR colors. Never negative.

    R16_UINT,
    RG16_UINT,
    RGBA16_UINT,
    R32_UINT,
    RG32_UINT,
    RGBA32_UINT,

    R16F,
    RG16F,
    RGBA16F,
    R32F,
    RG32F,
    RGBA32F,

    D32F,  ///< The only one for depth.

    // Compressed, in blocks of 4x4 pixels.
    BC4,  ///< One channel, 8 bytes per block.
    BC5,  ///< Two channels, 16 bytes per block.
    BC7,  ///< Color and alpha, 16 bytes per block.
    BC7_SRGB,
};
constexpr usize FMT_COUNT = std::to_underlying(Fmt::BC7_SRGB) + 1;

struct FmtInfo {
    vk::Format vk = vk::Format::eUndefined;
    u32 block_bytes = 0;
    u32 block_size = 1;  ///< Width and height of a block in pixels, 1 without compression.
    vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor;
    bool srgb = false;     ///< Shaders read and write linear values, and the card converts them.
    bool integer = false;  ///< Shaders read whole numbers, and only without a filter.
};
[[nodiscard]] const FmtInfo& fmtInfo(Fmt format);

/// Size of a mip. Every mip has half the size of the one before, but at least 1.
[[nodiscard]] vec2u mipExtent(vec2u extent, u32 mip);
/// Mips from this size down to 1x1.
[[nodiscard]] u32 mipCount(vec2u extent);

/// Size of the pixels without gaps: mip 0 with all layers, then mip 1 with all layers and so on.
/// Compressed ones always have whole blocks: a mip of 1x1 is one block too.
[[nodiscard]] u64 imageBytes(Fmt format, vec2u extent, u32 mips = 1, u32 layers = 1);
}  // namespace mle
