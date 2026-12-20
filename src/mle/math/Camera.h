#pragma once

#include <glm/gtc/quaternion.hpp>
#include <optional>

#include "Types.h"
#include "Types3D.h"

namespace mle {
/// An eye in the world, where z is up. Pixels start at the top left corner of the screen, and can have fractions.
struct Camera {
    vec3f pos{0.0F};
    quat turn = glm::identity<quat>();  ///< Without a turn it looks along y, and x is on the right.
    f32 fov = 0.75F;                    ///< Angle between the top and the bottom of the picture.
    f32 near = 0.1F;                    ///< Nothing closer is drawn. In the distance there is no end.

    /// Never lies on its side. When it looks straight down, y is at the top of the picture.
    static Camera lookAt(vec3f pos, vec3f target);

    /// For what flat water at this height shows: from below it, everything is seen where this camera sees it in the water, only with left and right changed.
    [[nodiscard]] Camera mirrored(f32 height) const;

    /// From the eye through a pixel, for example the one under the cursor.
    [[nodiscard]] Ray3f ray(vec2f pixel, vec2f screen) const;
    /// The pixel where a point is seen. It can be outside of the screen. Nothing when the point is behind the camera.
    [[nodiscard]] std::optional<vec2f> project(vec3f point, vec2f screen) const;

    // For shaders. The camera looks along -z there, x is on the right, and y goes up.

    [[nodiscard]] mat4f fromWorld() const;
    /// Depth is 1 at `near` and gets to 0 in the distance. The guard band is so many pixels wide on each side of the screen, and shows more of the
    /// same without a change of the part in the middle.
    [[nodiscard]] mat4f toPicture(vec2f screen, f32 guard = 0.0F) const;
};
}  // namespace mle
