#pragma once

#include <array>
#include <optional>
#include <span>

#include "Types.h"
#include "Types2D.h"

namespace mle {
class Sphere;

/// Distances along a ray.
struct NearFar {
    f32 near{};
    f32 far{};
};

/// Axis-aligned box.
class AABB final {
  public:
    AABB() = default;
    AABB(vec3f min, vec3f max) :
        min_(min),
        max_(max) {}

    /// Contains nothing until expand() is called.
    static AABB empty() { return {vec3f{inf<f32>()}, vec3f{-inf<f32>()}}; }
    static AABB fromPoints(std::span<const vec3f> points);

    [[nodiscard]] vec3f min() const { return min_; }
    [[nodiscard]] vec3f max() const { return max_; }
    // Halves first, because the size of a box from -max<f32>() to max<f32>() is infinite.
    [[nodiscard]] vec3f center() const { return (0.5F * min_) + (0.5F * max_); }
    [[nodiscard]] vec3f halfSize() const { return (0.5F * max_) - (0.5F * min_); }
    [[nodiscard]] vec3f size() const { return max_ - min_; }
    /// Every combination of min and max. x changes first, then y.
    [[nodiscard]] std::array<vec3f, 8> corners() const;

    void expand(vec3f p) {
        min_ = glm::min(min_, p);
        max_ = glm::max(max_, p);
    }
    void expand(const AABB& other) {
        min_ = glm::min(min_, other.min_);
        max_ = glm::max(max_, other.max_);
    }

    /// Smallest box around this one after the transform.
    [[nodiscard]] AABB transformed(const mat4f& m) const;

    [[nodiscard]] bool contains(vec3f p) const { return glm::all(glm::greaterThanEqual(p, min_)) && glm::all(glm::lessThanEqual(p, max_)); }
    [[nodiscard]] bool intersects(const AABB& other) const {
        return glm::all(glm::lessThanEqual(min_, other.max_)) && glm::all(glm::greaterThanEqual(max_, other.min_));
    }
    [[nodiscard]] bool intersects(const Sphere& sphere) const;

    void fields(this auto& self, auto& archive) { archive(self.min_, self.max_); }

  private:
    vec3f min_{0.0F};
    vec3f max_{0.0F};
};

class Sphere final {
  public:
    Sphere() = default;
    Sphere(vec3f center, f32 radius) :
        center_(center),
        radius_(radius) {}

    [[nodiscard]] vec3f center() const { return center_; }
    [[nodiscard]] f32 radius() const { return radius_; }
    void setCenter(vec3f center) { center_ = center; }
    void setRadius(f32 radius) { radius_ = radius; }

    [[nodiscard]] bool contains(vec3f point) const { return glm::distance2(point, center_) <= radius_ * radius_; }
    [[nodiscard]] bool intersects(const Sphere& other) const {
        const f32 reach = radius_ + other.radius_;
        return glm::distance2(center_, other.center_) <= reach * reach;
    }
    /// Distance to the surface, negative inside.
    [[nodiscard]] f32 signedDistance(vec3f point) const { return glm::distance(point, center_) - radius_; }

    void fields(this auto& self, auto& archive) { archive(self.center_, self.radius_); }

  private:
    vec3f center_{0.0F};
    f32 radius_ = 1.0F;
};

/// All points where dot(normal, point) == distance. The normal points to the positive side.
class Plane final {
  public:
    Plane() = default;
    Plane(vec3f normal, f32 distance) :
        normal_(normal),
        distance_(distance) {
        normalize();
    }
    Plane(vec3f normal, vec3f point_on_plane) :
        Plane(normal, glm::dot(normal, point_on_plane)) {}

    [[nodiscard]] vec3f normal() const { return normal_; }
    [[nodiscard]] f32 distance() const { return distance_; }

    /// Distance to the plane, negative on the side the normal points away from.
    [[nodiscard]] f32 signedDistance(vec3f point) const { return glm::dot(normal_, point) - distance_; }

    /// The one point on all three planes. Nothing when two of them are parallel.
    [[nodiscard]] static std::optional<vec3f> intersection(const Plane& a, const Plane& b, const Plane& c);

  private:
    void normalize();

    vec3f normal_{0.0F, 1.0F, 0.0F};
    f32 distance_{};
};

/// Starts at a point and goes on forever.
class Ray3f final {
  public:
    Ray3f() = default;
    /// Without a length the direction stays 0, and the ray only hits what its origin is in.
    Ray3f(vec3f origin, vec3f direction) :
        origin_(origin) {
        const f32 len = glm::length(direction);
        direction_ = len > 0.0F ? direction / len : vec3f{0.0F};
    }

    static Ray3f fromTo(vec3f from, vec3f to) { return {from, to - from}; }

    [[nodiscard]] vec3f origin() const { return origin_; }
    [[nodiscard]] vec3f direction() const { return direction_; }

    [[nodiscard]] vec3f at(f32 distance) const { return origin_ + (direction_ * distance); }

    // Distances from the origin. What lies behind the ray is not hit. The near distance is 0 when the ray starts inside.
    [[nodiscard]] std::optional<NearFar> intersect(const AABB& box) const;
    [[nodiscard]] std::optional<NearFar> intersect(const Sphere& sphere) const;
    [[nodiscard]] std::optional<f32> intersect(const Plane& plane) const;

    /// Closest point to this ray on the endless line through another one, e.g. to drag something along an axis with the mouse.
    /// Nothing when they are parallel or come closest behind this ray.
    [[nodiscard]] std::optional<vec3f> closestPointOnLine(const Ray3f& line) const;

  private:
    vec3f origin_{0.0F};
    vec3f direction_{0.0F, 0.0F, 1.0F};
};

/// What a camera sees. For matrices with a depth from 0 to 1. Reversed depth and an endless far plane work too.
class Frustum final {
  public:
    Frustum() = default;
    explicit Frustum(const mat4f& view_proj);

    [[nodiscard]] bool contains(vec3f point) const;
    // These can say true for something just outside, but never false for something visible.
    [[nodiscard]] bool intersects(const Sphere& sphere) const;
    [[nodiscard]] bool intersects(const AABB& box) const;

    /// Left, right, bottom, top and the two depth planes. All normals point inside.
    [[nodiscard]] const std::array<Plane, 6>& planes() const { return planes_; }

  private:
    std::array<Plane, 6> planes_;
};
}  // namespace mle

namespace fmt {
template <>
struct formatter<mle::NearFar> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::NearFar& nf, FormatContext& ctx) const {
        return format_to(ctx.out(), "[near:{}, far:{}]", nf.near, nf.far);
    }
};

template <>
struct formatter<mle::AABB> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::AABB& box, FormatContext& ctx) const {
        return format_to(ctx.out(), "[min:{}, max:{}]", box.min(), box.max());
    }
};

template <>
struct formatter<mle::Sphere> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::Sphere& s, FormatContext& ctx) const {
        return format_to(ctx.out(), "[center:{}, radius:{}]", s.center(), s.radius());
    }
};

template <>
struct formatter<mle::Plane> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::Plane& p, FormatContext& ctx) const {
        return format_to(ctx.out(), "[normal:{}, distance:{}]", p.normal(), p.distance());
    }
};

template <>
struct formatter<mle::Ray3f> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::Ray3f& r, FormatContext& ctx) const {
        return format_to(ctx.out(), "[origin:{}, direction:{}]", r.origin(), r.direction());
    }
};
}  // namespace fmt
