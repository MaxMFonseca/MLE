#include "Ground.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "mle/core/Assert.h"
#include "mle/utils/Utils.h"

namespace mle::light {
namespace {
/// The first t in (0, end] at which a * t^2 + b * t + c gets down to 0. c is above 0.
f32 firstZero(f32 a, f32 b, f32 c, f32 end) {
    const f32 disc = (b * b) - (4.0F * a * c);
    if (disc < 0.0F) {
        return inf<f32>();
    }
    const f32 q = -0.5F * (b + std::copysign(std::sqrt(disc), b));
    f32 first = inf<f32>();
    for (const f32 t : {q / a, c / q}) {
        if (t > 0.0F && t <= end) {
            first = std::min(first, t);
        }
    }
    return first;
}
}  // namespace

Ground::Ground(const std::function<f32(vec2f)>& height, f32 extent, f32 cell) :
    extent_(extent),
    cell_(cell),
    cells_(as<i32>(std::lround(2.0F * extent / cell))) {
    MLE_CHECK(cells_ > 0 && std::abs((as<f32>(cells_) * cell) - (2.0F * extent)) < 1e-3F, "{} is not a multiple of the cell size {}", 2.0F * extent, cell);
    heights_.reserve(as<usize>(cells_ + 1) * as<usize>(cells_ + 1));
    for (i32 y = 0; y <= cells_; ++y) {
        for (i32 x = 0; x <= cells_; ++x) {
            const bool border = x == 0 || y == 0 || x == cells_ || y == cells_;
            heights_.push_back(border ? 0.0F : height((vec2f{x, y} * cell) - extent));
        }
    }
    highest_ = std::ranges::max(heights_);
}

Ground::Patch Ground::patch(vec2i cell) const {
    const f32* row = &heights_[(as<usize>(cell.y) * as<usize>(cells_ + 1)) + as<usize>(cell.x)];
    const f32* next_row = row + cells_ + 1;
    return {.base = row[0], .along_x = row[1] - row[0], .along_y = next_row[0] - row[0], .twist = next_row[1] - next_row[0] - row[1] + row[0]};
}

std::pair<vec2i, vec2f> Ground::locate(vec2f pos) const {
    const vec2f place = (pos + extent_) / cell_;
    const vec2i cell = glm::clamp(vec2i{glm::floor(place)}, vec2i{0}, vec2i{cells_ - 1});
    return {cell, place - vec2f{cell}};
}

f32 Ground::height(vec2f pos) const {
    if (heights_.empty() || std::max(std::abs(pos.x), std::abs(pos.y)) >= extent_) {
        return 0.0F;
    }
    const auto [cell, uv] = locate(pos);
    const auto p = patch(cell);
    return p.base + (uv.x * p.along_x) + (uv.y * p.along_y) + (uv.x * uv.y * p.twist);
}

vec3f Ground::normal(vec2f pos) const {
    if (heights_.empty() || std::max(std::abs(pos.x), std::abs(pos.y)) >= extent_) {
        return {0.0F, 0.0F, 1.0F};
    }
    const auto [cell, uv] = locate(pos);
    const auto p = patch(cell);
    return glm::normalize(vec3f{-(p.along_x + (uv.y * p.twist)), -(p.along_y + (uv.x * p.twist)), cell_});
}

f32 Ground::intersect(vec3f origin, vec3f dir, f32 t_max) const {
    f32 flat = origin.z > 0.0F && dir.z < 0.0F ? -origin.z / dir.z : inf<f32>();
    flat = flat <= t_max ? flat : inf<f32>();
    if (heights_.empty()) {
        return flat;
    }

    f32 begin = 0.0F;
    f32 end = t_max;
    for (const auto axis : {0, 1}) {
        if (dir[axis] == 0.0F) {
            end = std::abs(origin[axis]) < extent_ ? end : 0.0F;
            continue;
        }
        const f32 a = (-extent_ - origin[axis]) / dir[axis];
        const f32 b = (extent_ - origin[axis]) / dir[axis];
        begin = std::max(begin, std::min(a, b));
        end = std::min(end, std::max(a, b));
    }
    if (begin >= end || flat < begin) {
        return flat;
    }
    const f32 hit = march(origin, dir, begin, end);
    if (hit < inf<f32>()) {
        return hit;
    }
    return flat > end ? flat : inf<f32>();
}

f32 Ground::march(vec3f origin, vec3f dir, f32 begin, f32 end) const {
    // Nothing is hit above the highest point.
    if (dir.z != 0.0F) {
        const f32 t = (highest_ - origin.z) / dir.z;
        (dir.z < 0.0F ? begin : end) = dir.z < 0.0F ? std::max(begin, t) : std::min(end, t);
    } else if (origin.z > highest_) {
        return inf<f32>();
    }
    if (begin >= end) {
        return inf<f32>();
    }

    const vec2f from = (vec2f{origin} + extent_) / cell_;
    const vec2f speed = vec2f{dir} / cell_;  // In cells
    vec2i cell = glm::clamp(vec2i{glm::floor(from + (speed * begin))}, vec2i{0}, vec2i{cells_ - 1});
    const auto leave = [&](int axis) {
        return speed[axis] == 0.0F ? inf<f32>() : (as<f32>(cell[axis] + (speed[axis] > 0.0F ? 1 : 0)) - from[axis]) / speed[axis];
    };
    vec2f next{leave(0), leave(1)};

    for (f32 t = begin; t < end;) {
        const int axis = next.x < next.y ? 0 : 1;
        const f32 until = std::max(t, std::min(next[axis], end));
        const auto p = patch(cell);
        const f32 z = origin.z + (t * dir.z);
        // A patch is never higher than its highest corner.
        const f32 top = p.base + std::max({0.0F, p.along_x, p.along_y, p.along_x + p.along_y + p.twist});
        if (std::min(z, origin.z + (until * dir.z)) <= top) {
            const vec2f uv = from + (speed * t) - vec2f{cell};
            const f32 above = z - (p.base + (uv.x * p.along_x) + (uv.y * p.along_y) + (uv.x * uv.y * p.twist));
            if (above <= 0.0F) {
                return t;
            }
            const f32 rise = dir.z - (p.along_x * speed.x) - (p.along_y * speed.y) - (p.twist * ((uv.x * speed.y) + (uv.y * speed.x)));
            const f32 hit = firstZero(-p.twist * speed.x * speed.y, rise, above, until - t);
            if (hit < inf<f32>()) {
                return t + hit;
            }
        }
        cell[axis] += speed[axis] > 0.0F ? 1 : -1;
        if (cell[axis] < 0 || cell[axis] >= cells_) {
            break;
        }
        next[axis] = leave(axis);
        t = until;
    }
    return inf<f32>();
}
}  // namespace mle::light
