#include "Types3D.h"

#include <algorithm>
#include <utility>

namespace mle {
AABB AABB::fromPoints(std::span<const vec3f> points) {
    AABB ret = empty();
    for (const auto& p : points) {
        ret.expand(p);
    }
    return ret;
}

std::array<vec3f, 8> AABB::corners() const {
    std::array<vec3f, 8> ret{};
    for (u32 i = 0; i < 8; ++i) {
        ret.at(i) = {(i & 1U) != 0 ? max_.x : min_.x, (i & 2U) != 0 ? max_.y : min_.y, (i & 4U) != 0 ? max_.z : min_.z};
    }
    return ret;
}

AABB AABB::transformed(const mat4f& m) const {
    if (min_.x > max_.x) {
        return *this;  // Still empty. Infinity * 0 would make it NaN.
    }
    // Each new axis takes the smaller or larger product of every old one (Arvo), so no corner is needed.
    vec3f new_min{m[3]};
    vec3f new_max{m[3]};
    for (int column = 0; column < 3; ++column) {
        const vec3f a = vec3f{m[column]} * min_[column];
        const vec3f b = vec3f{m[column]} * max_[column];
        new_min += glm::min(a, b);
        new_max += glm::max(a, b);
    }
    return {new_min, new_max};
}

bool AABB::intersects(const Sphere& sphere) const {
    return sphere.contains(glm::clamp(sphere.center(), min_, max_));
}

void Plane::normalize() {
    const f32 len = glm::length(normal_);
    // An endless far plane has no normal: everything is on its positive side, and that stays so.
    if (len > 0.0F) {
        normal_ /= len;
        distance_ /= len;
    }
}

std::optional<vec3f> Plane::intersection(const Plane& a, const Plane& b, const Plane& c) {
    const vec3f bc = glm::cross(b.normal_, c.normal_);
    const f32 det = glm::dot(a.normal_, bc);
    if (std::abs(det) < 1e-6F) {
        return std::nullopt;
    }
    return ((bc * a.distance_) + (glm::cross(c.normal_, a.normal_) * b.distance_) + (glm::cross(a.normal_, b.normal_) * c.distance_)) / det;
}

std::optional<NearFar> Ray3f::intersect(const AABB& box) const {
    NearFar ret{.near = 0.0F, .far = inf<f32>()};
    for (int i = 0; i < 3; ++i) {
        // Parallel to these two sides: the division below would make a NaN when the origin is exactly on one.
        if (direction_[i] == 0.0F) {
            if (origin_[i] < box.min()[i] || origin_[i] > box.max()[i]) {
                return std::nullopt;
            }
            continue;
        }

        f32 t0 = (box.min()[i] - origin_[i]) / direction_[i];
        f32 t1 = (box.max()[i] - origin_[i]) / direction_[i];
        if (direction_[i] < 0.0F) {  // Not t0 > t1, or a ray would hit an empty box
            std::swap(t0, t1);
        }
        ret.near = std::max(ret.near, t0);
        ret.far = std::min(ret.far, t1);
        if (ret.far < ret.near) {
            return std::nullopt;
        }
    }
    return ret;
}

std::optional<NearFar> Ray3f::intersect(const Sphere& sphere) const {
    const vec3f oc = origin_ - sphere.center();
    const f32 b = glm::dot(oc, direction_);
    // Not b * b - c: the difference of two large squares is only noise for a small sphere far away.
    const f32 disc = (sphere.radius() * sphere.radius()) - glm::distance2(oc, b * direction_);
    if (disc < 0.0F) {
        return std::nullopt;
    }
    const f32 root = std::sqrt(disc);
    if (root - b < 0.0F) {
        return std::nullopt;
    }
    return NearFar{.near = std::max(0.0F, -b - root), .far = root - b};
}

std::optional<f32> Ray3f::intersect(const Plane& plane) const {
    const f32 slope = glm::dot(plane.normal(), direction_);
    if (std::abs(slope) < 1e-6F) {
        return std::nullopt;
    }
    const f32 t = -plane.signedDistance(origin_) / slope;
    return t < 0.0F ? std::nullopt : std::optional{t};
}

std::optional<vec3f> Ray3f::closestPointOnLine(const Ray3f& line) const {
    const vec3f between = line.origin_ - origin_;
    const f32 b = glm::dot(line.direction_, direction_);
    const f32 denom = 1.0F - (b * b);
    const f32 along_ray = glm::dot(direction_, between);
    const f32 along_line = glm::dot(line.direction_, between);
    if (denom < 1e-6F || along_ray < b * along_line) {
        return std::nullopt;
    }
    return line.at(((b * along_ray) - along_line) / denom);
}

Frustum::Frustum(const mat4f& view_proj) {
    const mat4f rows = glm::transpose(view_proj);
    // Inside means -w <= x <= w, -w <= y <= w and 0 <= z <= w.
    const std::array<vec4f, 6> inside{rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1], rows[3] - rows[1], rows[2], rows[3] - rows[2]};
    for (usize i = 0; i < inside.size(); ++i) {
        planes_.at(i) = Plane{vec3f{inside.at(i)}, -inside.at(i).w};
    }
}

bool Frustum::contains(vec3f point) const {
    return std::ranges::all_of(planes_, [&](const Plane& p) { return p.signedDistance(point) >= 0.0F; });
}

bool Frustum::intersects(const Sphere& sphere) const {
    return std::ranges::all_of(planes_, [&](const Plane& p) { return p.signedDistance(sphere.center()) >= -sphere.radius(); });
}

bool Frustum::intersects(const AABB& box) const {
    const vec3f center = box.center();
    const vec3f half = box.halfSize();
    return std::ranges::all_of(planes_, [&](const Plane& p) { return p.signedDistance(center) >= -glm::dot(glm::abs(p.normal()), half); });
}
}  // namespace mle
