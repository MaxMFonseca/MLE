#pragma once

#include "mle/shaders/view.h"
#include "mle/utils/Color.h"

namespace mle {
/// Fog in a view. Finish::fog() draws it, and everything that can be seen through does it by itself with mle/fog.glsl. It is as bright as the light
/// around it, so it is dark in the night. FogLight gives it the light of sun and lamps, and their shadows. For a color of its own, it can be mixed like any
/// other data.
struct Fog {
    Color color = Color::WHITE;  ///< In white light

    // Mist on the ground. With a density of 1, a third of something is left behind one unit of it.
    f32 density = 0.0F;
    f32 height = 0.0F;  ///< Up to this z it is as dense as that.
    f32 fade = 1.0F;    ///< Above, each so many units leave a third of it.

    /// The mist lies in patches that drift with the wind. 0: it is the same everywhere. 1: there are places without any, and others with twice as much.
    /// Only when gfx.fog_light is on.
    f32 patches = 0.0F;
    f32 patch_size = 6.0F;    ///< From one to the next, about
    vec2f wind{0.3F, 0.15F};  ///< Units per second

    // In the distance, at all heights
    f32 haze = 0.0F;   ///< Its density
    f32 clear = 0.0F;  ///< There is none closer than this to the camera.

    /// Nobody sees the end of the map: a rectangle with round corners, or a circle when all three numbers are its radius.
    struct Edge {
        vec2f center{0.0F};
        vec2f size{0.0F};  ///< From the center to the sides
        f32 radius = 0.0F;
        f32 width = 0.0F;  ///< So far inside of the edge the fog begins. On the edge it hides everything. 0: there is no edge.
    };
    Edge edge{};

    /// For shaders. What has a number that makes no sense is left out: the mist, the haze or the edge. A channel of the color is dark then.
    [[nodiscard]] FogData data() const;
};
}  // namespace mle
