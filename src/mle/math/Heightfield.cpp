#include "Heightfield.h"

#include <algorithm>
#include <cmath>

#include "mle/core/Logger.h"

namespace mle {
namespace {
constexpr i32 BLOCK = 16;             // Cells in each direction
constexpr u32 LARGEST_SIDE = 16'384;  // A gigabyte of heights, so nobody asks for more by mistake.

/// A ray in cells from the first corner of the field, only z stays as it is.
struct Line {
    vec2d from;
    vec2d dir;
    f64 z;
    f64 dz;

    [[nodiscard]] f64 zAt(f64 t) const { return z + (dz * t); }
};

/// Visits the squares of a grid in the order in which a ray comes through them. The ones at the border go on forever.
class Walk final {
  public:
    Walk(const Line& ray, f64 square, vec2i first, vec2i last, f64 start) :
        from_(ray.from),
        dir_(ray.dir),
        square_(square),
        first_(first),
        last_(last),
        begin_(start) {
        const vec2d p = glm::floor((ray.from + (ray.dir * start)) / square);
        at_ = vec2i{glm::clamp(p, vec2d{first}, vec2d{last})};
        end_ = std::min(border(0), border(1));
    }

    [[nodiscard]] vec2i at() const { return at_; }
    // Where the ray comes into this square and where it leaves. The last end is infinite.
    [[nodiscard]] f64 begin() const { return begin_; }
    [[nodiscard]] f64 end() const { return end_; }

    void next() {
        const int axis = border(0) <= border(1) ? 0 : 1;
        at_[axis] += dir_[axis] > 0.0 ? 1 : -1;
        begin_ = end_;
        end_ = std::min(border(0), border(1));
    }

  private:
    [[nodiscard]] f64 border(int axis) const {
        if (dir_[axis] > 0.0 && at_[axis] < last_[axis]) {
            return (((at_[axis] + 1) * square_) - from_[axis]) / dir_[axis];
        }
        if (dir_[axis] < 0.0 && at_[axis] > first_[axis]) {
            return ((at_[axis] * square_) - from_[axis]) / dir_[axis];
        }
        return inf<f64>();
    }

    vec2d from_;
    vec2d dir_;
    f64 square_;
    vec2i first_;
    vec2i last_;
    vec2i at_{};
    f64 begin_;
    f64 end_{};
};

bool finite(vec3f v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

/// Says what is wrong, if something is.
bool usable(const Heightfield::CI& ci) {
    const auto good = [](u32 side) { return side >= 2 && side <= LARGEST_SIDE; };
    if (good(ci.size.x) && good(ci.size.y) && ci.cell > 0.0F && finite({ci.origin, ci.cell})) {
        return true;
    }
    MLE_E("Heightfield: {} corners with cells of {} at {}. The ground is flat now. Each side needs 2 to {} corners, and cells are larger than 0.", ci.size,
          ci.cell, ci.origin, LARGEST_SIDE);
    return false;
}

/// Heights that are not finite would spread to everything that stands there.
void repair(std::span<f32> heights) {
    for (auto& h : heights) {
        if (!std::isfinite(h)) {
            MLE_W_EVERY(1s, "Heightfield: a height is {}. It is 0 now.", h);
            h = 0.0F;
        }
    }
}
}  // namespace

struct Heightfield::Cell {
    // The names say x and y of the corner.
    f64 h00;
    f64 h10;
    f64 h01;
    f64 h11;

    /// For a place from 0 to 1 in this cell. Exact at the corners, so neighbours agree about the height of their border.
    [[nodiscard]] f64 height(vec2d p) const {
        return p.x > p.y ? (h00 * (1.0 - p.x)) + (h10 * (p.x - p.y)) + (h11 * p.y) : (h00 * (1.0 - p.y)) + (h01 * (p.y - p.x)) + (h11 * p.x);
    }
    /// How much it rises to the next corner in x and y.
    [[nodiscard]] vec2d slope(vec2d p) const { return p.x > p.y ? vec2d{h10 - h00, h11 - h10} : vec2d{h11 - h01, h01 - h00}; }
    /// Where a ray that is in this cell from a to end comes into the ground.
    [[nodiscard]] std::optional<f64> hit(const Line& ray, vec2i cell, f64 a, f64 end) const {
        const vec2d p = ray.from - vec2d{cell};
        const auto above = [&](f64 t) { return ray.zAt(t) - height(glm::clamp(p + (ray.dir * t), 0.0, 1.0)); };
        f64 above_a = above(a);
        if (above_a <= 0.0) {
            return a;
        }
        // The way above the ground changes evenly up to the cut, and again behind it.
        for (const f64 b : {(p.x - p.y) / (ray.dir.y - ray.dir.x), end}) {
            if (!(b > a && b <= end)) {
                continue;
            }
            if (b == inf<f64>()) {  // Far outside the ground stays as it is.
                return ray.dz < 0.0 ? std::optional{a - (above_a / ray.dz)} : std::nullopt;
            }
            const f64 above_b = above(b);
            if (above_b <= 0.0) {
                return a + ((b - a) * (above_a / (above_a - above_b)));
            }
            a = b;
            above_a = above_b;
        }
        return std::nullopt;
    }
};

Heightfield::Heightfield(const CI& ci, std::vector<f32> heights) {
    if (!usable(ci)) {
        return;
    }
    if (heights.size() != as<usize>(ci.size.x) * ci.size.y) {
        MLE_E("Heightfield: {} heights for {} corners. The ground is flat now.", heights.size(), ci.size);
        return;
    }
    ci_ = ci;
    heights_ = std::move(heights);
    repair(heights_);
    block_count_ = ((vec2i{ci.size} - 2) / BLOCK) + 1;
    block_max_.resize(as<usize>(block_count_.x) * as<usize>(block_count_.y));
    updateBlocks({0, 0}, vec2i{ci.size} - 1);
}

Heightfield Heightfield::rasterize(const CI& ci, std::span<const Triangle> triangles, f32 limit, f32 none) {
    if (!usable(ci)) {
        return {};
    }
    const f64 cell = ci.cell;
    const f64 tolerance = 0.01 * cell;
    const vec2d last{ci.size - 1U};
    std::vector<f32> heights(as<usize>(ci.size.x) * ci.size.y, -inf<f32>());
    for (const auto& triangle : triangles) {
        if (!std::ranges::all_of(triangle, finite)) {
            MLE_W_EVERY(1s, "Heightfield: a triangle has a corner that is infinite or not a number, and is left out.");
            continue;
        }
        const vec3d origin{ci.origin, 0.0F};
        const std::array<vec3d, 3> p{vec3d{triangle[0]} - origin, vec3d{triangle[1]} - origin, vec3d{triangle[2]} - origin};
        const vec3d normal = glm::cross(p[1] - p[0], p[2] - p[0]);
        if (!(std::abs(normal.z) > 0.1 * glm::length(normal))) {
            continue;  // A wall, steeper than 84 degrees, or a triangle without an area
        }
        const vec2d low = glm::min(vec2d{p[0]}, glm::min(vec2d{p[1]}, vec2d{p[2]}));
        const vec2d high = glm::max(vec2d{p[0]}, glm::max(vec2d{p[1]}, vec2d{p[2]}));
        const vec2i from{glm::clamp(glm::ceil((low - tolerance) / cell), vec2d{0.0}, last + 1.0)};
        const vec2i to{glm::clamp(glm::floor((high + tolerance) / cell), vec2d{-1.0}, last)};
        for (i32 y = from.y; y <= to.y; ++y) {
            for (i32 x = from.x; x <= to.x; ++x) {
                const vec2d corner = vec2d{x, y} * cell;
                const auto inside = [&](const vec3d& a, const vec3d& b) {
                    const vec2d edge{b - a};
                    const vec2d to_corner = corner - vec2d{a};
                    return ((edge.x * to_corner.y) - (edge.y * to_corner.x)) * glm::sign(normal.z) >= -tolerance * glm::length(edge);
                };
                if (!inside(p[0], p[1]) || !inside(p[1], p[2]) || !inside(p[2], p[0])) {
                    continue;
                }
                const auto h = as<f32>(p[0].z - (glm::dot(vec2d{normal}, corner - vec2d{p[0]}) / normal.z));
                f32& highest = heights[(as<usize>(y) * ci.size.x) + as<usize>(x)];
                if (h <= limit && h > highest) {
                    highest = h;
                }
            }
        }
    }
    std::ranges::replace(heights, -inf<f32>(), none);
    return Heightfield{ci, std::move(heights)};
}

Heightfield::Cell Heightfield::cellAt(vec2i cell) const {
    const vec2i last = vec2i{ci_.size} - 1;
    const vec2i a = glm::clamp(cell, vec2i{0}, last);
    const vec2i b = glm::clamp(cell + 1, vec2i{0}, last);
    const auto at = [this](i32 x, i32 y) { return as<f64>(heights_[(as<usize>(y) * ci_.size.x) + as<usize>(x)]); };
    return {.h00 = at(a.x, a.y), .h10 = at(b.x, a.y), .h01 = at(a.x, b.y), .h11 = at(b.x, b.y)};
}

f32 Heightfield::height(vec2f pos) const {
    if (std::isnan(pos.x) || std::isnan(pos.y)) {
        MLE_W_EVERY(1s, "Heightfield: asked for the height at {}", pos);
    }
    const vec2d last{ci_.size - 1U};
    const vec2d p = toCells(pos);
    const vec2d inside{std::min(std::max(0.0, p.x), last.x), std::min(std::max(0.0, p.y), last.y)};  // In this order NaN becomes 0
    const vec2i cell = glm::min(vec2i{inside}, vec2i{last} - 1);
    return as<f32>(cellAt(cell).height(inside - vec2d{cell}));
}

vec3f Heightfield::normal(vec2f pos) const {
    const vec2d last{ci_.size - 1U};
    const vec2d p = toCells(pos);
    if (!(p.x >= 0.0 && p.y >= 0.0 && p.x <= last.x && p.y <= last.y)) {
        return {0.0F, 0.0F, 1.0F};
    }
    const vec2i cell = glm::min(vec2i{p}, vec2i{last} - 1);
    return vec3f{glm::normalize(vec3d{-cellAt(cell).slope(p - vec2d{cell}), ci_.cell})};
}

std::optional<f32> Heightfield::raycast(const Ray3f& ray) const {
    if (!finite(ray.origin()) || !finite(ray.direction())) {
        MLE_W_EVERY(1s, "Heightfield: cannot follow the ray {}", ray);
        return std::nullopt;
    }
    const Line line{.from = toCells(vec2d{ray.origin()}), .dir = vec2d{ray.direction()} / as<f64>(ci_.cell), .z = ray.origin().z, .dz = ray.direction().z};
    Walk block{line, BLOCK, {0, 0}, block_count_ - 1, 0.0};
    while (true) {
        const f64 lowest = line.zAt(line.dz < 0.0 ? block.end() : block.begin());
        if (lowest <= block_max_[(as<usize>(block.at().y) * as<usize>(block_count_.x)) + as<usize>(block.at().x)]) {
            Walk cell{line, 1.0, {-1, -1}, vec2i{ci_.size} - 1, block.begin()};
            while (true) {
                if (const auto t = cellAt(cell.at()).hit(line, cell.at(), cell.begin(), cell.end())) {
                    return *t <= max<f32>() ? std::optional{as<f32>(*t)} : std::nullopt;
                }
                if (cell.end() >= block.end()) {
                    break;
                }
                cell.next();
            }
        }
        if (block.end() == inf<f64>()) {
            return std::nullopt;
        }
        block.next();
    }
}

void Heightfield::set(const Recti& corners, std::span<const f32> heights) {
    const usize width = as<usize>(corners.width());
    if (heights.size() != width * as<usize>(corners.height())) {
        MLE_E("Heightfield: {} heights for the corners {}. Nothing has changed.", heights.size(), corners);
        return;
    }
    // As i64, because a rectangle may end behind the largest i32.
    const vec2<i64> first = glm::max(vec2<i64>{corners.pos()}, i64{0});
    const vec2<i64> end = glm::min(vec2<i64>{corners.pos()} + vec2<i64>{corners.size()}, vec2<i64>{ci_.size});
    if (first.x >= end.x || first.y >= end.y) {
        return;
    }
    for (i64 y = first.y; y < end.y; ++y) {
        const auto row = heights.subspan((as<usize>(y - corners.top()) * width) + as<usize>(first.x - corners.left()), as<usize>(end.x - first.x));
        const auto target = std::span{heights_}.subspan((as<usize>(y) * ci_.size.x) + as<usize>(first.x), row.size());
        std::ranges::copy(row, target.begin());
        repair(target);
    }
    updateBlocks(vec2i{first}, vec2i{end} - 1);
}

Recti Heightfield::cornersIn(const Rectf& area) const {
    const vec2d last{ci_.size - 1U};
    constexpr f64 TOLERANCE = 0.01;  // Of a cell. A corner on the edge belongs to the area, and a float is hardly ever exactly there.
    // NaN stays NaN in both, and is no corner then.
    const vec2d first = glm::max(glm::ceil(toCells(area.min()) - TOLERANCE), 0.0);
    const vec2d end = glm::min(glm::floor(toCells(area.max()) + TOLERANCE), last) + 1.0;
    return first.x < end.x && first.y < end.y ? Recti{vec2i{first}, vec2i{end - first}} : Recti{};
}

void Heightfield::updateBlocks(vec2i first, vec2i last) {
    // The corners on the border of a block belong to both sides.
    const vec2i first_block = glm::max(first - 1, 0) / BLOCK;
    const vec2i last_block = glm::min(last / BLOCK, block_count_ - 1);
    for (i32 by = first_block.y; by <= last_block.y; ++by) {
        for (i32 bx = first_block.x; bx <= last_block.x; ++bx) {
            const vec2i from = vec2i{bx, by} * BLOCK;
            const vec2i to = glm::min(from + BLOCK, vec2i{ci_.size} - 1);
            f32 highest = -inf<f32>();
            for (i32 y = from.y; y <= to.y; ++y) {
                const auto row = std::span{heights_}.subspan((as<usize>(y) * ci_.size.x) + as<usize>(from.x), as<usize>(to.x - from.x) + 1);
                highest = std::max(highest, std::ranges::max(row));
            }
            block_max_[(as<usize>(by) * as<usize>(block_count_.x)) + as<usize>(bx)] = highest;
        }
    }
}
}  // namespace mle
