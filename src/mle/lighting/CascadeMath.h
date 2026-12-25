#pragma once

#include <array>
#include <span>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"

namespace mle {
/// How much work goes into indirect light. OFF is the same light everywhere, for previews.
enum class GiQuality : u8 { OFF, LOW, MEDIUM, HIGH };
}  // namespace mle

/// The numbers of the radiance cascades: indirect light from the picture of the camera. Shaders get all of them from here.
///
/// All passes work on small pictures. One of their texels is several pixels wide, and all lengths are in texels if nothing else is said. Probes sit on
/// what the camera sees, in one grid for each cascade. Cascade i has probes that are 2^i times as far apart as those of the first one, with 2^i times as
/// many rays, which begin and end 2^i times as far away. A direction is an angle around the line from the probe to the camera, and a ray looks at
/// everything in its half plane. Two directions next to each other become one stored ray, which the cascade before reads.
namespace mle::cascades {
inline constexpr u32 MAX_LEVELS = 6;
inline constexpr u32 MIN_SIDE = 64;           ///< Pixels of the visible picture.
inline constexpr vec2u MAX_SIZE{7680, 4320};  ///< The same, either way up.
inline constexpr u32 USUAL_ROWS = 270;        ///< Texels from the top to the bottom of the visible picture, more or less.
inline constexpr u32 MOST_TEXELS = 210'000;   ///< In the visible picture. Very wide ones get larger texels instead.

// ---- Rays
inline constexpr f32 RAMP = 0.15F;                            ///< Half the width in which a cascade hands over to the next one, as a part of its reach.
inline constexpr f32 TAIL = 0.15F;                            ///< Rays go on after that, because wide samples find some lights late.
inline constexpr f32 EARLY = 0.5F;                            ///< A cascade begins that many distances of its probes before the last one ends.
inline constexpr std::array<f32, 2> LONG_AFTER{6.0F, 48.0F};  ///< Steps are twice as long from here on, and twice as long again.
inline constexpr f32 STEEPEST = 0.25F;                        ///< Smallest cosine between a surface and the ray to the camera. Less is endlessly steep.
inline constexpr f32 FLATTEST = 0.25F;                        ///< Smallest cosine of the sun, when the light of a hidden side is guessed from the other one.
inline constexpr f32 LIFT = 1.0F;                             ///< World units above the ground from which light from below is averaged.
inline constexpr f32 TOUCH = 0.05F;                           ///< World units between two surfaces that are still one thing.

// ---- Solid things that go down to the ground on their hidden side
inline constexpr u32 MOST_AWAY = 64;    ///< To their far edge. Wider ones are solid down to the ground.
inline constexpr f32 EDGE_GAP = 0.15F;  ///< World units, besides what one step on a flat top is. A larger one is another thing.

// ---- Glowing air. Its picture has light, and place and size multiplied with the brightness (red + green + blue), so that averages are right.
inline constexpr u32 AIR_MIPS = 5;
inline constexpr u32 AIR_STEP = 1U << (AIR_MIPS - 1);
inline constexpr f32 AIR_BRIGHTEST = 4000.0F;  ///< Brighter air is as bright as this, otherwise its places and heights would be too large.
inline constexpr f32 AIR_UNITS = 16.0F;        ///< Heights are divided by this, places in the picture by the other one. So they fit into half floats.
inline constexpr f32 AIR_TEXELS = 256.0F;
inline constexpr f32 BORDER = 8.0F;      ///< It fades out that far from the border of the picture. The rest comes from a list of lights.
inline constexpr u32 MOST_OUTSIDE = 32;  ///< Lights in that list.

// ---- Lights that a ray stores
inline constexpr u32 SLOTS = 4;           ///< It can tell that many apart, see slotOf().
inline constexpr f32 LOW_LIGHT = 0.15F;   ///< Tangent of the angle above the horizontal where the slot of low lights ends.
inline constexpr f32 NEAR_LIGHT = 0.75F;  ///< Distances of the probes after the end of the last cascade where the slot of near lights ends.
inline constexpr f32 LIGHT_SIZE = 0.15F;  ///< Half of it in world units, when something hides a light.
inline constexpr u32 RAY_BYTES = 68;      ///< Of a stored ray, all numbers together.
inline constexpr u32 LIGHT_BYTES = 24;    ///< Of a probe of the first cascade.

// ---- From probe to probe, and to the pixels
inline constexpr f32 LEAST_WEIGHT = 0.063F;  ///< Of one of the four probes around a place. Those with less are left out.
inline constexpr f32 WEIGHT_SLOPE = 30.0F;   ///< They lose it slowly: it is multiplied with this times what is above the least one, up to 1.
inline constexpr f32 IN_FRONT = 2.0F;        ///< Probes in front of a surface lose weight, those behind it much more, see planeWeight().
inline constexpr f32 BEHIND = 8.0F;
inline constexpr f32 OFF_PLANE = 20.0F;  ///< The same between a probe and a pixel, for each world unit.
inline constexpr f32 LONELY = 0.01F;     ///< A pixel reads 16 probes when its four have less weight together.
inline constexpr f32 DARKEST = 0.15F;    ///< A pixel gets at least this part of the light that a surface like that of the probe gets.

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
    vec2i first{0};  ///< Texel of the first one. Those outside of the picture sit on the texel next to them, see texelOf().
    u32 spacing = 0;
    u32 dirs = 0;
    u32 group = 0;         ///< Probes that one group of threads does. With one thread for two directions all groups have the same size.
    f32 reach = 0.0F;      ///< Where its rays hand over to those of the next cascade, more or less.
    f32 begin = 0.0F;      ///< Of its rays.
    f32 known = 0.0F;      ///< Until here the cascade before knows everything. 0 for the first one.
    f32 ramp_from = 0.0F;  ///< Between these two the next cascade takes over. Endless for the last one.
    f32 ramp_to = 0.0F;
    f32 end = 0.0F;
    f32 near_until = 0.0F;  ///< Lights have a slot of their own until here.

    [[nodiscard]] u32 probes() const { return size.x * size.y; }
    [[nodiscard]] u32 storedRays() const { return probes() * (dirs / 2); }
    /// The place of a probe in a picture of that size.
    [[nodiscard]] vec2u texelOf(vec2u probe, vec2u picture) const;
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
    [[nodiscard]] std::span<const Level> all() const { return {level.data(), levels}; }
    /// A pixel somewhere in the texel. Those outside of the picture become the ones next to them.
    [[nodiscard]] vec2u pixelOf(vec2u texel_at, vec2u inside, vec2u extent) const;
    /// Of the picture of the glowing air. All of its mips are exactly half as large as the one before. What is more than `size` stays black.
    [[nodiscard]] vec2u airSize() const { return (size + AIR_STEP - 1U) / AIR_STEP * AIR_STEP; }
    [[nodiscard]] vec2f toTexels(vec2f px) const { return (px + vec2f{shift}) / as<f32>(texel); }
    [[nodiscard]] vec2f toPixels(vec2f at) const { return (at * as<f32>(texel)) - vec2f{shift}; }
    /// Video memory of all small pictures, stored rays and probes.
    [[nodiscard]] u64 bytes() const;
};

/// The steps of one ray over the small pictures, in texels from its probe. Each stands for the part of the ray half its length before and after it.
struct Walk {
    f32 u = 0.0F;  ///< The middle of the step.
    f32 length = 1.0F;
    f32 texel = 1.0F;  ///< Length from one texel to the next one, along the longer axis.
    u32 doubled = 0;

    /// place and move: of the probe, and in the picture for one texel, both along the longer axis.
    Walk(const Level& level, f32 place, f32 move, f32 texel_length);
    void next();
    /// Where the texel is that the step looks at. The middle of a long step is on the border between two texels, and rounding must not decide which one
    /// it takes. So it is always the nearer one.
    [[nodiscard]] f32 look() const;

  private:
    void grow();
};

/// The part of a light in some distance that this cascade has to bring. The next one has the rest: together they are 1.
[[nodiscard]] f32 share(const Level& level, f32 distance);
/// 1 - share(), for a light that goes evenly from distance - around to distance + around.
[[nodiscard]] f32 restAfter(const Level& level, f32 distance, f32 around);

/// Which lights of a ray are added up to one: those below the horizontal, low ones, higher ones, and near ones. The rays of the last cascade may
/// have found near ones too, and only for a light that is alone it's possible to say how much of it. `tangent` is that of its angle above the horizontal.
[[nodiscard]] u32 slotOf(const Level& level, f32 tangent, f32 distance);

/// The part of glowing air that is in the picture, for a place that far away from the border.
[[nodiscard]] f32 insideShare(f32 to_border);
/// The part that the picture lacks of a light, which is `radius` wide on both sides of a place in the small pictures.
[[nodiscard]] f32 outsideShare(vec2f place, f32 radius, vec2u size);

/// The mip of the glowing air for the distance between two rays of a level. It is mixed with the one after it.
[[nodiscard]] u32 airMip(const Level& level, f32 distance);
/// The part of that one after it, for a light whose real distance is known. 0 to 1 over the middle half between two mips.
[[nodiscard]] f32 airMix(const Level& level, f32 distance, u32 mip);

/// Weight of a probe that is `off` in front of the surface of another one, in distances of the probes.
[[nodiscard]] f32 planeWeight(f32 off);
/// How much a surface gets of light with this cosine to its normal beyond what a vector says, so that normals which lean away from it are right on average.
[[nodiscard]] f32 wrap(f32 cos);
}  // namespace mle::cascades
