#include "View.h"

#include <cmath>

#include "mle/utils/Utils.h"

namespace mle::light {
View::View(const Camera& camera, vec2u visible, u32 guard) :
    camera_(camera),
    visible_(visible),
    guard_(guard),
    pixels_per_slope_(0.5F * as<f32>(visible.y) / std::tan(0.5F * camera.fov_y)),
    forward_(0.0F, std::cos(camera.pitch), -std::sin(camera.pitch)),
    right_(1.0F, 0.0F, 0.0F),
    up_(0.0F, std::sin(camera.pitch), std::cos(camera.pitch)) {
    eye_ = camera.target - (forward_ * camera.distance);
    step_x_ = right_ / pixels_per_slope_;
    step_y_ = -up_ / pixels_per_slope_;
    const vec2f middle = vec2f{extent()} * 0.5F;
    corner_ = forward_ - (middle.x * step_x_) - (middle.y * step_y_);
}

vec3f View::project(vec3f pos) const {
    const vec3f rel = pos - eye_;
    const f32 depth = glm::dot(rel, forward_);
    const vec2f slope{glm::dot(rel, right_) / depth, -glm::dot(rel, up_) / depth};
    return {(vec2f{extent()} * 0.5F) + (slope * pixels_per_slope_), depth};
}

vec2f View::projectDirection(vec3f pos, vec3f dir) const {
    const vec3f rel = pos - eye_;
    const f32 depth = glm::dot(rel, forward_);
    const f32 deeper = glm::dot(dir, forward_);
    const vec2f place{glm::dot(rel, right_), -glm::dot(rel, up_)};
    const vec2f move{glm::dot(dir, right_), -glm::dot(dir, up_)};
    return (move * depth - place * deeper) * (pixels_per_slope_ / (depth * depth));
}

vec2i View::groundMoved() const {
    return vec2i{glm::round(-projectDirection(camera_.target, {vec2f{camera_.target}, 0.0F}))};
}
}  // namespace mle::light
