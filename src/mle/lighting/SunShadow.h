#pragma once

#include "mle/graph/Graph.h"
#include "mle/math/Types.h"
#include "mle/shaders/view.h"

namespace mle {
/// The shadow map of the sun for one view and one frame. Whoever knows the things of the world draws them into it, and Lights reads it.
///
/// const SunShadow shadow{g, view, {.sun_dir = day.sun_dir, .heights = {0.0F, 14.0F}}};
/// g.graphics("Sun").depth(shadow.map, Clear{}).run([=, this](Pass& p) { ... });
///
/// Everything in Frustum{shadow.view_proj} has to be drawn, also what the camera does not see, with .depth_clamp = true and without a bias.
/// Setting: gfx.shadow_size. Render thread.
struct SunShadow {
    struct CreateInfo {
        vec3f sun_dir{0.0F, 0.0F, 1.0F};  ///< To the sun, in any length
        vec2f heights{0.0F, 10.0F};       ///< The lowest and the highest z of everything that can be seen or throws a shadow
        f32 distance = 100.0F;            ///< Shadows end this far in front of the camera. When it sees the horizon, less makes them sharper.
    };
    using CI = CreateInfo;

    GraphImage map{};
    mat4f view_proj{};  ///< From the world to the map. Depth is 1 at the end that is closer to the sun. y goes down, as in all pictures.
    f32 pixel = 0.0F;   ///< Size of a pixel of the map in the world

    SunShadow() = default;
    SunShadow(Graph& g, const ViewData& view, const CI& ci);

    /// Without the image, for one with so many pixels on each side. Any thread. When the camera moves to the side or turns around, places in the world
    /// stay where they are in a pixel of the map, so the edges of shadows do not swim. When it zooms or looks up and down, they move a little now and
    /// then, because the map gets another size.
    [[nodiscard]] static SunShadow fit(const ViewData& view, const CI& ci, u32 size);
    /// The same with a length of 1. Straight up when it says nothing.
    [[nodiscard]] static vec3f direction(vec3f sun_dir);
};
}  // namespace mle
