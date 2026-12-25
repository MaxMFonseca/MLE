#include "CascadeSlice.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>

#include "WorldReference.h"
#include "mle/lighting/CascadeMath.h"

namespace mle::light {
namespace {
/// A number without a sign and with 5 bits for the exponent.
f32 smallFloat(f32 v, i32 mantissa) {
    if (!(v > 0.0F)) {
        return 0.0F;
    }
    const f32 scale = std::ldexp(1.0F, mantissa - std::max(std::ilogb(v), -14));
    const f32 largest = 65536.0F - std::ldexp(1.0F, 15 - mantissa);
    return std::min(largest, std::nearbyint(v * scale) / scale);
}
}  // namespace

f32 cosOf(f32 c) {
    return std::isinf(c) ? std::copysign(1.0F, c) : c / std::sqrt(1.0F + (c * c));
}

f32 sinOf(f32 c) {
    return std::isinf(c) ? 0.0F : 1.0F / std::sqrt(1.0F + (c * c));
}

f32 angleOf(f32 c) {
    if (std::isinf(c)) {
        return c > 0.0F ? 0.0F : glm::pi<f32>();
    }
    return std::atan2(1.0F, c);
}

f32 halfFloat(f32 v) {
    return std::isinf(v) ? v : glm::unpackHalf1x16(glm::packHalf1x16(v));
}

vec3f packedColor(vec3f v) {
    return {smallFloat(v.r, 6), smallFloat(v.g, 6), smallFloat(v.b, 5)};
}

f32 brightness(vec3f v) {
    return v.r + v.g + v.b;
}

void Blocked::raise(const Part& part) {
    if (part.to > horizon_) {
        near_ = part.to > horizon_ + cascades::SAME_EDGE ? part.near : near_;
        horizon_ = part.to;
    }
}

void Blocked::add(const Part& part) {
    // Everything on the side of a wall is seen in the same direction. The first edge counts then, and not the one that rounding makes a bit higher
    const auto both = [](const Part& x, const Part& y) {
        return Part{std::min(x.from, y.from), std::max(x.to, y.to), y.to > x.to + cascades::SAME_EDGE ? y.near : x.near};
    };
    Part& a = floating_[0];
    Part& b = floating_[1];
    if (part.from <= horizon_) {
        raise(part);
    } else if (a.from == inf<f32>()) {
        a = part;
    } else if (part.from <= a.to && part.to >= a.from) {
        a = both(a, part);
    } else {
        b = b.from == inf<f32>() ? part : both(b, part);
    }
    // A higher horizon can reach what floated, and the first part the second one
    for (u32 i = 0; i < 2; ++i) {
        if (a.from <= horizon_) {
            raise(a);
            a = b;
            b = {};
        } else if (b.from <= horizon_) {
            raise(b);
            b = {};
        }
    }
    if (b.from <= a.to && b.to >= a.from) {
        a = both(a, b);
        b = {};
    }
}

f32 Blocked::openShare(f32 lo, f32 hi) const {
    const f32 all = hi - lo;
    lo = std::max(lo, horizon_);
    f32 length = std::max(0.0F, hi - lo);
    for (const Part& part : floating_) {
        length -= std::max(0.0F, std::min(hi, part.to) - std::max(lo, part.from));
    }
    return std::max(0.0F, length) / all;
}

Slice::Slice(const View& view, vec3f pos, vec3f ray_through, f32 depth, f32 turn, f32 texel) :
    to_camera(glm::normalize(-ray_through)),
    ray(ray_through),
    near_eye(1.0F / depth) {
    const auto [x, y] = axesAround(to_camera);
    const f32 angle = turn * glm::two_pi<f32>();
    side = (x * std::cos(angle)) + (y * std::sin(angle));
    move = glm::normalize(view.projectDirection(pos, side));
    ray_step = ((view.stepX() * move.x) + (view.stepY() * move.y)) * texel;
    to_side = glm::dot(ray_step, side);
    scale = glm::length(ray) * depth / to_side;
    offset = glm::dot(ray_step, to_camera) / to_side;
    level = -side.z / to_camera.z;
}

f32 Slice::heightAt(f32 texels, f32 c) const {
    const f32 inv_depth = ((c - offset) * texels / scale) + near_eye;
    return (c - level) * to_camera.z * texels * to_side / inv_depth;
}

f32 Slice::texelsTo(f32 near, f32 c) const {
    const f32 inverse = (scale * to_side * near) + offset - c;
    return inverse > 1e-6F ? scale * near_eye / inverse : inf<f32>();
}

void ProbeLight::add(vec3f energy, vec3f dir) {
    if (const f32 cos = glm::dot(normal_, dir); cos > 0.0F) {
        add(energy, dir, cascades::wrap(cos));
    }
}

void ProbeLight::addRange(const Slice& s, f32 lo, f32 hi, vec3f radiance) {
    // The surface sees everything above this one
    lo = std::max(lo, -glm::dot(normal_, s.side) / std::max(1e-3F, glm::dot(normal_, s.to_camera)));
    if (lo >= hi || radiance == vec3f{0.0F}) {
        return;
    }
    const f32 a = angleOf(lo);
    const f32 b = angleOf(hi);
    const f32 up = 0.5F * ((sinOf(lo) * sinOf(lo)) - (sinOf(hi) * sinOf(hi)));
    const f32 out = 0.5F * ((a - (cosOf(lo) * sinOf(lo))) - (b - (cosOf(hi) * sinOf(hi))));
    const auto wrap_at = [&](f32 angle) {
        return cascades::wrap(std::max(0.0F, glm::dot(normal_, (s.to_camera * std::cos(angle)) + (s.side * std::sin(angle)))));
    };
    const f32 more = (cosOf(hi) - cosOf(lo)) * ((wrap_at(a) + wrap_at(b) + (4.0F * wrap_at(0.5F * (a + b)))) / 6.0F);
    add(radiance, (s.to_camera * up) + (s.side * out), more);
}

void ProbeLight::add(vec3f energy, vec3f dir, f32 more) {
    const vec4f weight{(dir - (normal_ * more)) * width_, more * width_};
    for (i32 k = 0; k < 3; ++k) {
        colors_[as<usize>(k)] += energy[k] * weight;
    }
}
}  // namespace mle::light
