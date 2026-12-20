#pragma once

#include <algorithm>
#include <array>

#include "mle/core/Result.h"
#include "mle/shaders/cascades.h"
#include "mle/utils/Types.h"

namespace mle {
/// How much work goes into indirect light. OFF is the same light everywhere, for previews.
enum class GiQuality : u8 { OFF, LOW, MEDIUM, HIGH, ULTRA };
}  // namespace mle

/// The numbers of the radiance cascades: indirect light from the picture of the camera. Those that shaders
/// need too are in mle/shaders/cascades.h.
///
/// All passes work on small pictures. One of their texels is several pixels wide, and all lengths are in texels if nothing else is said. Probes sit on
/// what the camera sees, in one grid for each cascade. Cascade i has probes that are 2^i times as far apart as those of the first one, with 2^i times as
/// many rays, which begin and end 2^i times as far away. A direction is an angle around the line from the probe to the camera, and a ray looks at
/// everything in its half plane. Two directions next to each other become one stored ray, which the cascade before reads.
///
/// A texel has the shape of its middle pixel and the average light of all. What glows is no surface there but a cloud of small lights, together with fire
/// and magic. Pictures of it in several sizes make sure that the rays, which are texels apart, find small ones too, and always as bright as they are.
///
/// A ray stores what it finds as a few lights with a place, not as light from an angle. A probe that reads it sees these lights from its own position, so
/// their direction, their distance and what hides them are right again.
namespace mle::cascades {
inline constexpr u32 MIN_SIDE = 64;           ///< Pixels of the visible picture.
inline constexpr vec2u MAX_SIZE{7680, 4320};  ///< The same, either way up.
/// Whether a visible picture can have this size
[[nodiscard]] constexpr bool isPossible(vec2u size) {
    const u32 wide = std::max(size.x, size.y);
    const u32 narrow = std::min(size.x, size.y);
    return narrow >= MIN_SIDE && wide <= MAX_SIZE.x && narrow <= MAX_SIZE.y;
}
inline constexpr u32 USUAL_ROWS = 270;        ///< Texels from the top to the bottom of the visible picture, more or less.
inline constexpr u32 MOST_TEXELS = 210'000;   ///< In the visible picture. Very wide ones get larger texels instead.

inline constexpr u32 AIR_STEP = 1U << (AIR_MIPS - 1);  ///< The size of the picture of the glowing air is a multiple of it.
inline constexpr u32 RAY_BYTES = sizeof(CascadeRayData);

/// What the quality changes.
struct Settings {
    u32 spacing = 3;    ///< Between the probes of the first cascade.
    u32 dirs = 24;      ///< Of each of them.
    f32 reach = 22.0F;  ///< Where their rays hand over.
    u32 levels = 4;     ///< Cascades. The rays of the last one end at the border of the picture.

    /// Not for GiQuality::OFF, which has no cascades.
    [[nodiscard]] static Settings of(GiQuality quality);
    /// An error, with a message, when something can't work.
    [[nodiscard]] Result validate() const;

    bool operator==(const Settings&) const = default;
};

/// One cascade.
struct Level {
    vec2u size{0U};  ///< Probes. Only those that the visible picture needs.
    vec2i first{0};  ///< Texel of the first one. Those outside of the picture sit on the texel next to them.
    u32 spacing = 0;
    u32 dirs = 0;
    u32 group = 0;         ///< Probes that one group of threads does. With one thread for each direction all groups have the same size.
    f32 reach = 0.0F;      ///< Where its rays hand over to those of the next cascade, more or less.
    f32 begin = 0.0F;      ///< Of its rays.
    f32 known = 0.0F;      ///< Until here the cascade before knows everything. 0 for the first one.
    f32 ramp_from = 0.0F;  ///< Between these two the next cascade takes over. Endless for the last one.
    f32 ramp_to = 0.0F;
    f32 end = 0.0F;
    f32 near_until = 0.0F;  ///< Lights have a slot of their own until here.

    [[nodiscard]] u32 probes() const { return size.x * size.y; }
    [[nodiscard]] u32 storedRays() const { return probes() * (dirs / 2); }
};

/// Everything that depends on the size of the picture.
struct Layout {
    struct CI {
        vec2u visible{0U};      ///< Pixels.
        u32 guard = 0;          ///< Pixels on each side that the camera sees as well, but nobody else.
        vec2i ground_moved{0};  ///< Pixels that the ground in the middle of the picture has moved since the start. The grid sticks to it.
    };

    u32 texel = 1;   ///< Pixels, in both directions.
    vec2u size{0U};  ///< Of the small pictures.
    vec2i shift{0};  ///< Pixels that the first texel begins before the picture. Texel t covers the pixels t * texel - shift and the ones after it.
    std::array<Level, MAX_LEVELS> level{};
    u32 levels = 0;

    /// Everything is checked, and what is wrong is in the log.
    [[nodiscard]] static Expected<Layout> make(const Settings& settings, const CI& ci);

    /// Pixels in one texel for a visible picture of that size. The number of texels stays about the same.
    [[nodiscard]] static u32 texelFor(vec2u visible);
    /// A pixel somewhere in the texel. Those outside of the picture become the ones next to them.
    [[nodiscard]] vec2u pixelOf(vec2u texel_at, vec2u inside, vec2u extent) const;
    /// Of the picture of the glowing air. All of its mips are exactly half as large as the one before. What is more than `size` stays black.
    [[nodiscard]] vec2u airSize() const { return (size + AIR_STEP - 1U) / AIR_STEP * AIR_STEP; }
    [[nodiscard]] vec2f toTexels(vec2f px) const { return (px + vec2f{shift}) / as<f32>(texel); }
};

/// The part that the picture lacks of a light, which is `radius` wide on both sides of a place in the small pictures.
[[nodiscard]] f32 outsideShare(vec2f place, f32 radius, vec2u size);

}  // namespace mle::cascades
