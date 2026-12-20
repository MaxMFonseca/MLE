#include "Camera.h"

#include <cmath>

namespace mle {
Camera Camera::lookAt(vec3f pos, vec3f target) {
    const vec3f d = target - pos + 0.0F;  // Makes 0 of -0, which std::atan2() takes for another direction.
    const quat around = glm::angleAxis(std::atan2(-d.x, d.y), vec3f{0.0F, 0.0F, 1.0F});
    const quat up = glm::angleAxis(std::atan2(d.z, std::hypot(d.x, d.y)), vec3f{1.0F, 0.0F, 0.0F});
    return {.pos = pos, .turn = around * up};
}

Camera Camera::mirrored(f32 height) const {
    Camera ret = *this;
    ret.pos.z = (2.0F * height) - pos.z;
    // Up is down, and then right is left, because a camera cannot change only one of them.
    ret.turn = quat{turn.w, -turn.x, -turn.y, turn.z} * quat{0.0F, 0.0F, 1.0F, 0.0F};
    return ret;
}

Ray3f Camera::ray(vec2f pixel, vec2f screen) const {
    // One unit in front of the eye, the picture is this high to both sides of the middle.
    const f32 half = std::tan(fov * 0.5F);
    // A window without a height has only a middle.
    const vec2f p = screen.y > 0.0F ? ((pixel * 2.0F) - screen) * (half / screen.y) : vec2f{0.0F};
    return {pos, turn * vec3f{p.x, 1.0F, -p.y}};
}

std::optional<vec2f> Camera::project(vec3f point, vec2f screen) const {
    const vec3f p = glm::conjugate(turn) * (point - pos);
    const f32 half = std::tan(fov * 0.5F);
    const vec2f pixel = (screen + (vec2f{p.x, -p.z} * (screen.y / (half * p.y)))) * 0.5F;
    const bool seen = p.y > 0.0F && std::isfinite(pixel.x) && std::isfinite(pixel.y);
    return seen ? std::optional{pixel} : std::nullopt;
}

mat4f Camera::fromWorld() const {
    const mat3f axes = glm::transpose(mat3f{turn * vec3f{1.0F, 0.0F, 0.0F}, turn * vec3f{0.0F, 0.0F, 1.0F}, turn * vec3f{0.0F, -1.0F, 0.0F}});
    mat4f ret{axes};
    ret[3] = vec4f{-(axes * pos), 1.0F};
    return ret;
}

mat4f Camera::toPicture(vec2f screen, f32 guard) const {
    const vec2f scale = screen.y / std::tan(fov * 0.5F) / (screen + (2.0F * guard));
    mat4f ret{0.0F};
    ret[0][0] = scale.x;
    ret[1][1] = -scale.y;  // Pixels go down.
    ret[2][3] = -1.0F;
    ret[3][2] = near;
    return ret;
}
}  // namespace mle
