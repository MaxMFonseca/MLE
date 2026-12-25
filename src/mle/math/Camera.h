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

    /// Never lies on its side. When it looks straight down, y is at the top of the picture.
    static Camera lookAt(vec3f pos, vec3f target);

    /// From the eye through a pixel, for example the one under the cursor.
    [[nodiscard]] Ray3f ray(vec2f pixel, vec2f screen) const;
    /// The pixel where a point is seen. It can be outside of the screen. Nothing when the point is behind the camera.
    [[nodiscard]] std::optional<vec2f> project(vec3f point, vec2f screen) const;
};
}  // namespace mle
