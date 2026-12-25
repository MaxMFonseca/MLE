#pragma once

#include "mle/utils/Types.h"

namespace mle::light {
/// The camera of a top-down game. z points up, and the top of the picture is at +y.
struct Camera {
    vec3f target{0.0F};     ///< Seen in the middle of the picture.
    f32 pitch = 1.25F;      ///< Radians below the horizon. Pi / 2 looks straight down.
    f32 distance = 23.75F;  ///< From the target.
    f32 fov_y = glm::radians(42.0F);
};

/// Turns pixels into rays and back.
///
/// The guard band is a border around the visible picture in which the camera sees more of the same scene. Positions are in pixels from the
/// top left corner of the whole picture with its guard band. The middle of the first pixel is at (0.5, 0.5).
class View final {
  public:
    View() = default;
    View(const Camera& camera, vec2u visible, u32 guard = 0);

    [[nodiscard]] vec2u visible() const { return visible_; }                 ///< Without the guard band.
    [[nodiscard]] vec2u extent() const { return visible_ + (2U * guard_); }  ///< With it.
    [[nodiscard]] u32 guard() const { return guard_; }
    [[nodiscard]] const Camera& camera() const { return camera_; }
    [[nodiscard]] vec3f eye() const { return eye_; }
    [[nodiscard]] vec3f forward() const { return forward_; }
    /// Pixels per world unit at the target, across the picture.
    [[nodiscard]] f32 pixelsPerUnit() const { return pixels_per_slope_ / camera_.distance; }

    /// What is seen at px in some depth is at eye() + ray(px) * depth. The length is not 1, but one step further is one unit deeper.
    /// It changes by the same vector from each pixel to the next.
    [[nodiscard]] vec3f ray(vec2f px) const { return corner_ + (px.x * step_x_) + (px.y * step_y_); }
    [[nodiscard]] vec3f stepX() const { return step_x_; }
    [[nodiscard]] vec3f stepY() const { return step_y_; }

    /// x and y are the position in the picture, z is the depth. Only for places in front of the camera.
    [[nodiscard]] vec3f project(vec3f pos) const;
    /// How the position in the picture changes when a place moves by dir.
    [[nodiscard]] vec2f projectDirection(vec3f pos, vec3f dir) const;
    /// The ground in the middle of the picture, in pixels since the camera was at 0. A renderer adds up the steps from picture to picture instead, so that
    /// nothing moves when the camera comes closer.
    [[nodiscard]] vec2i groundMoved() const;

  private:
    Camera camera_;
    vec2u visible_{0U};
    u32 guard_ = 0;
    f32 pixels_per_slope_ = 1.0F;
    vec3f eye_{0.0F};
    vec3f forward_{0.0F};
    vec3f right_{0.0F};
    vec3f up_{0.0F};
    vec3f corner_{0.0F};
    vec3f step_x_{0.0F};
    vec3f step_y_{0.0F};
};
}  // namespace mle::light
