#pragma once

#include <algorithm>
#include <span>
#include <vector>

#include "mle/shaders/view.h"
#include "mle/utils/Color.h"

namespace mle {
/// An sRGB color as an artist writes it, as light. Everything that comes from a file or a game gets linear here, and nothing twice.
///
/// All light has one unit: how bright a white card looks in it, compared with a surface that has an emission of 1.
[[nodiscard]] inline vec3f lightColor(const Color& color, f32 power) {
    return vec3f{color.toLinear()} * power;
}

/// A light that reaches its surroundings directly. It works from outside of the picture too.
struct Lamp {
    vec3f pos{0.0F};
    Color color = Color::WHITE;
    f32 power = 1.0F;   ///< As bright is a white card one unit away. In twice the distance it is a quarter.
    f32 reach = 10.0F;  ///< In this distance the light has gone out smoothly.
    f32 size = 0.1F;    ///< Radius of what glows. Closer than this the light does not get brighter.
    /// Things are in its way, see LampShadows. As long as it stays where it is, that costs little: only shadows of what moves are drawn again.
    bool shadow = false;

    /// Closer than this, squared, the light does not get brighter. The smallest lamp has a size of 0.01.
    [[nodiscard]] f32 size2() const { return std::max(1e-4F, size * size); }  // In this order, because the size can be no number.
    /// For a glowing ball of this size: it looks as bright as it has to for the light around it.
    [[nodiscard]] vec3f emission() const { return lightColor(color, power / size2()); }
};

/// Where the shadow of a lamp is in the map of LampShadows
struct LampShadow {
    u32 layer = 0;        ///< The first of its sides
    f32 strength = 0.0F;  ///< 0: it shines through everything.
};

/// Finds the lamps for each part of a picture, on the CPU. mle/light.glsl reads them. Any thread, one at a time.
class LampTiles final {
  public:
    /// Lamps that cannot be seen are left out, and those with numbers that make no sense. When there are more than MAX_LAMPS, the bright ones
    /// close to the middle of the picture win. The last ones are darker, so none of them jumps while things move.
    /// `shadows` has one for each lamp, or none at all.
    void build(std::span<const Lamp> lamps, const ViewData& view, std::span<const LampShadow> shadows = {});
    /// How much a lamp matters in this picture. 0 when nobody sees its light.
    [[nodiscard]] static f32 weightOf(const Lamp& lamp, const ViewData& view);
    /// About how much of the light of a lamp the picture shows. Unlike weightOf() it says little about lamps outside of the picture, even with a large reach,
    /// and less about those that are far away from the eye.
    [[nodiscard]] static f32 lightIn(const Lamp& lamp, const ViewData& view);

    [[nodiscard]] std::span<const LampData> lamps() const { return lamps_; }
    /// Row by row, or nothing without lamps
    [[nodiscard]] std::span<const LampTile> tiles() const { return tiles_; }

  private:
    struct Seen {
        const Lamp* lamp = nullptr;
        vec3f pos{};        // For the camera: x to the right, y down, and z in front of it
        f32 weight = 0.0F;  // How much it matters
    };

    [[nodiscard]] static Seen see(const Lamp& lamp, const ViewData& view);
    void find(std::span<const Lamp> lamps, const ViewData& view);
    /// Sets the bit of the newest lamp.
    void mark(const Seen& seen, const ViewData& view);

  private:
    // All of them keep their memory.
    std::vector<Seen> seen_;
    std::vector<LampData> lamps_;
    std::vector<LampTile> tiles_;
};
}  // namespace mle
