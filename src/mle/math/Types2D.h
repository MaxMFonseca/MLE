#pragma once

#include <spdlog/fmt/ranges.h>

#include <array>
#include <span>
#include <vector>

#include "Types.h"
#include "mle/core/Assert.h"
#include "mle/utils/Utils.h"

namespace mle {
template <typename T>
class Rect;
using Rectu = Rect<u32>;
using Recti = Rect<i32>;
using Rectf = Rect<f32>;
using Rectd = Rect<f64>;

/// Axis-aligned rectangle. A negative size moves the position instead, so left <= right and top <= bottom.
template <typename T>
class Rect final {
  public:
    constexpr Rect() = default;
    constexpr Rect(T x, T y, T width, T height) {
        setPos(x, y);
        setSize(width, height);
    }
    constexpr Rect(vec2<T> pos, vec2<T> size) :
        Rect(pos.x, pos.y, size.x, size.y) {}

    constexpr void setPosX(T v) { pos_.x = v; }
    constexpr void setPosY(T v) { pos_.y = v; }
    constexpr void setPos(vec2<T> pos) { pos_ = pos; }
    constexpr void setPos(T x, T y) { setPos({x, y}); }

    constexpr void setSizeX(T v) {
        size_.x = v;
        normalizeX();
    }
    constexpr void setSizeY(T v) {
        size_.y = v;
        normalizeY();
    }
    constexpr void setWidth(T v) { setSizeX(v); }
    constexpr void setHeight(T v) { setSizeY(v); }
    constexpr void setSize(vec2<T> size) {
        setSizeX(size.x);
        setSizeY(size.y);
    }
    constexpr void setSize(T width, T height) { setSize({width, height}); }

    constexpr void set(T x, T y, T width, T height) { set({x, y}, {width, height}); }
    constexpr void set(vec2<T> pos, vec2<T> size) {
        setPos(pos);
        setSize(size);
    }

    // Moves one edge and leaves the other three where they are.
    constexpr void setLeft(T v) {
        const T old_right = right();
        pos_.x = v;
        setSizeX(old_right - v);
    }
    constexpr void setRight(T v) { setSizeX(v - pos_.x); }
    constexpr void setTop(T v) {
        const T old_bottom = bottom();
        pos_.y = v;
        setSizeY(old_bottom - v);
    }
    constexpr void setBottom(T v) { setSizeY(v - pos_.y); }

    constexpr void move(vec2<T> offset) { pos_ += offset; }

    /// Grows until the point is inside.
    constexpr void expand(vec2<T> p) {
        const vec2<T> new_max = glm::max(max(), p);
        pos_ = glm::min(pos_, p);
        size_ = new_max - pos_;
    }
    constexpr void expand(std::span<const vec2<T>> points) {
        for (const auto& p : points) {
            expand(p);
        }
    }
    constexpr void expand(const Rect& other) {
        expand(other.min());
        expand(other.max());
    }
    /// Moves every edge outwards by this much.
    constexpr void expandTBLR(T t, T b, T l, T r) {
        setTop(top() - t);
        setBottom(bottom() + b);
        setLeft(left() - l);
        setRight(right() + r);
    }

    /// Smallest rectangle around the points.
    [[nodiscard]] static constexpr Rect fromPoints(std::span<const vec2<T>> points) {
        MLE_ASSERT(!points.empty());
        Rect r{points[0], {}};
        r.expand(points);
        return r;
    }

    [[nodiscard]] constexpr vec2<T> pos() const { return pos_; }
    [[nodiscard]] constexpr vec2<T> size() const { return size_; }
    [[nodiscard]] constexpr T width() const { return size_.x; }
    [[nodiscard]] constexpr T height() const { return size_.y; }

    [[nodiscard]] constexpr T left() const { return pos_.x; }
    [[nodiscard]] constexpr T right() const { return pos_.x + size_.x; }
    [[nodiscard]] constexpr T top() const { return pos_.y; }
    [[nodiscard]] constexpr T bottom() const { return pos_.y + size_.y; }

    [[nodiscard]] constexpr vec2<T> min() const { return pos_; }
    [[nodiscard]] constexpr vec2<T> max() const { return pos_ + size_; }
    [[nodiscard]] constexpr vec2<T> center() const
        requires std::is_floating_point_v<T>
    {
        return pos_ + (size_ * T(0.5));
    }

    /// {0, 0} is the top-left corner and {1, 1} the bottom-right one.
    [[nodiscard]] constexpr vec2<T> localCoords(vec2<T> point) const
        requires std::is_floating_point_v<T>
    {
        return (point - pos_) / size_;
    }
    /// localCoords() of the closest point inside.
    [[nodiscard]] constexpr vec2<T> clampPoint(vec2<T> point) const
        requires std::is_floating_point_v<T>
    {
        return glm::clamp(localCoords(point), T(0), T(1));
    }
    /// Position and size of another rectangle in localCoords() of this one.
    [[nodiscard]] constexpr Rect relativeTo(const Rect& to) const
        requires std::is_floating_point_v<T>
    {
        return {localCoords(to.pos_), to.size_ / size_};
    }

    /// The edges belong to the rectangle.
    [[nodiscard]] constexpr bool contains(vec2<T> p) const { return p.x >= left() && p.x <= right() && p.y >= top() && p.y <= bottom(); }
    [[nodiscard]] constexpr bool intersects(const Rect& o) const {
        return left() <= o.right() && right() >= o.left() && top() <= o.bottom() && bottom() >= o.top();
    }

    /// The part inside the bounds. It has no size and lies on the nearest edge when there is none.
    [[nodiscard]] constexpr Rect clampedTo(const Rect& bounds) const {
        const vec2<T> new_min = glm::clamp(min(), bounds.min(), bounds.max());
        const vec2<T> new_max = glm::clamp(max(), bounds.min(), bounds.max());
        return {new_min, new_max - new_min};
    }

    /// Same center, other size.
    [[nodiscard]] constexpr Rectf scaled(f32 f) const {
        const auto r = asF32();
        const auto new_size = r.size() * f;
        return {r.center() - (new_size * 0.5F), new_size};
    }

    [[nodiscard]] constexpr Rect<f32> asF32() const { return {vec2<f32>(pos_), vec2<f32>(size_)}; }
    [[nodiscard]] constexpr Rect<i32> asI32() const { return {vec2<i32>(pos_), vec2<i32>(size_)}; }
    /// {top, bottom, left, right}
    [[nodiscard]] constexpr std::array<T, 4> asTBLR() const { return {top(), bottom(), left(), right()}; }

    [[nodiscard]] constexpr bool operator==(const Rect& other) const
        requires(!std::is_floating_point_v<T>)
    = default;
    [[nodiscard]] constexpr bool almostEqual(const Rect& o, T epsilon) const
        requires std::is_floating_point_v<T>
    {
        return glm::all(glm::equal(pos_, o.pos_, epsilon)) && glm::all(glm::equal(size_, o.size_, epsilon));
    }

  private:
    constexpr void normalizeX() {
        if (size_.x < 0) {
            pos_.x += size_.x;
            size_.x = -size_.x;
        }
    }
    constexpr void normalizeY() {
        if (size_.y < 0) {
            pos_.y += size_.y;
            size_.y = -size_.y;
        }
    }

  private:
    vec2<T> pos_{};  ///< Top-left corner.
    vec2<T> size_{};
};

/// Polygon with its vertices in order.
class Polygon2f final {
  public:
    Polygon2f() = default;
    explicit Polygon2f(std::vector<vec2f> verts) :
        verts_(std::move(verts)) {}

    [[nodiscard]] const std::vector<vec2f>& vertices() const { return verts_; }
    [[nodiscard]] vec2f vertex(usize i) const { return verts_.at(i); }
    [[nodiscard]] usize vertexCount() const { return verts_.size(); }

    [[nodiscard]] Rectf boundingBox() const { return verts_.empty() ? Rectf{} : Rectf::fromPoints(verts_); }

    /// Removes vertices that change the outline by less than epsilon (Ramer-Douglas-Peucker). 0 does nothing.
    void simplify(f32 epsilon);

  private:
    std::vector<vec2f> verts_;
};

class Circle final {
  public:
    Circle() = default;
    Circle(vec2f center, f32 radius) :
        center_(center),
        radius_(radius) {}

    [[nodiscard]] vec2f center() const { return center_; }
    [[nodiscard]] f32 radius() const { return radius_; }
    void setCenter(vec2f center) { center_ = center; }
    void setRadius(f32 radius) { radius_ = radius; }

    /// Distance to the line of the circle, negative inside.
    [[nodiscard]] f32 signedDistance(vec2f point) const { return glm::length(point - center_) - radius_; }
    /// Closest point on the line of the circle.
    [[nodiscard]] vec2f closestPoint(vec2f point) const;

    [[nodiscard]] bool contains(vec2f point) const { return glm::distance2(point, center_) <= radius_ * radius_; }
    [[nodiscard]] bool intersects(const Circle& o) const;
    [[nodiscard]] bool intersects(const Rectf& rect) const { return contains(glm::clamp(center_, rect.min(), rect.max())); }

  private:
    vec2f center_{};
    f32 radius_{};
};
}  // namespace mle

namespace fmt {
template <typename T>
struct formatter<mle::Rect<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::Rect<T>& rect, FormatContext& ctx) const {
        return format_to(ctx.out(), "[pos:{}, size:{}]", rect.pos(), rect.size());
    }
};

template <>
struct formatter<mle::Polygon2f> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::Polygon2f& polygon, FormatContext& ctx) const {
        return fmt::format_to(ctx.out(), "[vertices:{}]", fmt::join(polygon.vertices(), " "));
    }
};
}  // namespace fmt
