#pragma once

#include <utility>

#include "mle/cook/File.h"
#include "mle/math/Camera.h"

namespace mle {
[[nodiscard]] inline cook::Transform between(const cook::Transform& a, const cook::Transform& b, f32 t) {
    return {.position = glm::mix(a.position, b.position, t), .rotation = glm::slerp(a.rotation, b.rotation, t), .scale = glm::mix(a.scale, b.scale, t)};
}
[[nodiscard]] inline Camera between(const Camera& a, const Camera& b, f32 t) {
    return {.pos = glm::mix(a.pos, b.pos, t), .turn = glm::slerp(a.turn, b.turn, t), .fov = glm::mix(a.fov, b.fov, t), .near = b.near};
}

/// Something at the last step of the game and at the one before. Pictures show it between the two, see FramePacket::alpha.
///
/// Moving<cook::Transform> place_ = start;  // It stands, or jumps there.
/// place_.move(next);                       // In every step, also when it stays where it is
template <typename T>
struct Moving {
    T before{};
    T now{};

    Moving() = default;
    Moving(const T& value) :  // NOLINT(google-explicit-constructor): something that stands
        before(value),
        now(value) {}

    void move(const T& next) { before = std::exchange(now, next); }
    [[nodiscard]] T at(f32 alpha) const { return between(before, now, alpha); }
};
}  // namespace mle
