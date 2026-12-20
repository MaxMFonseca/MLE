#include "TopDownCamera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "mle/core/Logger.h"
#include "mle/math/Easing.h"
#include "mle/utils/RNG.h"

namespace mle {
namespace {
constexpr f32 TAU = 2.0F * std::numbers::pi_v<f32>;
constexpr f64 SHAKES_PER_SECOND = 25.0;

/// Whether a number from the game can be used. Far away from 0 a float has no digits left for a camera.
bool usable(vec3f v, const char* what) {
    constexpr f32 LARGEST = 1e7F;
    if (std::abs(v.x) <= LARGEST && std::abs(v.y) <= LARGEST && std::abs(v.z) <= LARGEST) {
        return true;
    }
    MLE_W_EVERY(1s, "TopDownCamera: {} makes no sense and is left out: {}", what, v);
    return false;
}

/// Never fails, also when the range is the wrong way around.
f32 clampTo(f32 v, vec2f range) {
    return std::min(std::max(v, range.x), range.y);
}

/// A way from -1 to 1 in both directions that changes smoothly.
vec2f noise(u64 seed, f64 time) {
    const auto at = [seed](u64 i) {
        RNG rng{seed + (i * 0x9e3779b97f4a7c15ULL)};
        const f32 x = rng.rngf(-1.0F, 1.0F);
        return vec2f{x, rng.rngf(-1.0F, 1.0F)};
    };
    const f64 step = std::floor(time);
    const auto i = as<u64>(step);
    return glm::mix(at(i), at(i + 1), glm::smoothstep(0.0F, 1.0F, as<f32>(time - step)));
}
}  // namespace

TopDownCamera::TopDownCamera(const CI& ci) :
    ci_(ci) {
    angles_.target = {ci.yaw, clampTo(ci.pitch, ci.pitch_range), clampTo(ci.distance, ci.distance_range)};
}

void TopDownCamera::follow(vec3f pos) {
    if (usable(pos, "follow()")) {
        follow_ = pos;
    }
}

void TopDownCamera::turn(f32 yaw, f32 pitch) {
    if (!usable({yaw, pitch, 0.0F}, "turn()")) {
        return;
    }
    angles_.target.y = clampTo(angles_.target.y + pitch, ci_.pitch_range);
    angles_.target.x += yaw;
    // Whole circles change nothing, and small numbers stay exact.
    const f32 circles = std::round(angles_.target.x / TAU) * TAU;
    angles_.target.x -= circles;
    angles_.last.x -= circles;
}

void TopDownCamera::zoom(f32 distance) {
    if (usable({distance, 0.0F, 0.0F}, "zoom()")) {
        angles_.target.z = clampTo(angles_.target.z + distance, ci_.distance_range);
    }
}

void TopDownCamera::lookAhead(vec2f direction) {
    if (usable({direction, 0.0F}, "lookAhead()")) {
        ahead_ = direction / std::max(1.0F, glm::length(direction));
    }
}

void TopDownCamera::push(vec2f way) {
    if (usable({way, 0.0F}, "push()")) {
        push_ += way;
    }
}

void TopDownCamera::shake(f32 strength) {
    if (usable({strength, 0.0F, 0.0F}, "shake()")) {
        shake_ = clampTo(shake_ + std::max(strength, 0.0F), {0.0F, 1.0F});
    }
}

void TopDownCamera::Runner::run(f32 dt, f32 half_life) {
    const vec3f moved = target - last;
    last = target;
    // The target has moved in a straight line since the last time. Only so it does not matter how often this is called.
    const f32 x = std::numbers::ln2_v<f32> * dt / std::max(0.0F, half_life);
    behind = (behind * std::exp(-x)) + (moved * (x > 0.0F ? std::expm1(-x) / x : -1.0F));
}

void TopDownCamera::update(f32 dt, const Heightfield* ground) {
    dt = usable({dt, 0.0F, 0.0F}, "update()") ? std::max(0.0F, dt) : 0.0F;
    const auto run = [&](Runner& runner, f32 half_life) {
        if (jump_) {
            runner = {.target = runner.target, .last = runner.target};
        } else if (dt > 0.0F) {
            runner.run(dt, half_life);
        }
        return runner.value();
    };

    const vec3f angles = run(angles_, ci_.turn_half_life);
    const quat around = glm::angleAxis(angles.x, vec3f{0.0F, 0.0F, 1.0F});

    point_.target = follow_ + (around * vec3f{ahead_.x, -ahead_.y, 0.0F} * ci_.look_ahead);
    if (ci_.limits) {
        point_.target = {glm::clamp(vec2f{point_.target}, ci_.limits->min(), ci_.limits->max()), point_.target.z};
    }
    const vec3f point = run(point_, ci_.follow_half_life);

    push_ = approach(push_, vec2f{0.0F}, dt, ci_.push_half_life);
    if (shake_ > 0.0F) {
        // What is left of a long step does not count, or the next shake would not be the same at every frame rate.
        const f32 length = std::max(0.0F, ci_.shake_time);
        shaken_ += std::min(dt, shake_ * length);
        shake_ = std::max(0.0F, shake_ - (dt / length));
    }
    const vec2f shake = noise(ci_.seed, shaken_ * SHAKES_PER_SECOND) * (shake_ * shake_ * ci_.shake_size);

    const vec3f look_at = point + vec3f{push_ + shake, 0.0F};
    const f32 back = angles.z * std::cos(angles.y);
    vec3f pos = look_at + (around * vec3f{0.0F, -back, angles.z * std::sin(angles.y)});
    if (ground != nullptr) {
        pos.z = std::max(pos.z, ground->height(vec2f{pos}) + ci_.above_ground);
    }
    const f32 pitch = std::atan2(pos.z - look_at.z, back);

    // The settings may be wrong too. Then it stays where it was, and starts again as soon as they are right.
    jump_ = !usable(pos, "the place that the settings give");
    if (!jump_) {
        camera_ = {.pos = pos, .turn = around * glm::angleAxis(-pitch, vec3f{1.0F, 0.0F, 0.0F}), .fov = ci_.fov};
    }
}
}  // namespace mle
