#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "Types.h"
#include "Types2D.h"
#include "Types3D.h"

namespace mle {
/// The ground of a map as a grid of heights. Up is z.
///
/// Each cell is two triangles, always cut from its corner with the smallest x and y to the one with the largest. This is a promise: the
/// terrain is drawn with the same triangles, so a foot on height() stands on the picture.
/// Outside of the field the ground goes on with the height of the border. Everything below the ground is solid.
///
/// Plain data. Every thread may read it while nobody calls set().
class Heightfield final {
  public:
    struct CreateInfo {
        vec2f origin{};    ///< Place of the first corner, the one with the smallest x and y.
        f32 cell = 1.0F;   ///< Side of a cell.
        vec2u size{2, 2};  ///< Corners, one more than cells in each direction.
    };
    using CI = CreateInfo;
    using Triangle = std::array<vec3f, 3>;

    /// Flat, at 0.
    Heightfield() = default;
    /// Has one height for each corner, row by row, x first. If the numbers make no sense it is flat and the log says why.
    Heightfield(const CI& ci, std::vector<f32> heights);

    /// Takes the highest surface at each corner, for rooms made of models. What is above `limit` does not count, for example a roof.
    /// Where nothing is, the ground is at `none`. Walls and gaps smaller than a hundredth of a cell do not matter.
    static Heightfield rasterize(const CI& ci, std::span<const Triangle> triangles, f32 limit = inf<f32>(), f32 none = 0.0F);

    [[nodiscard]] f32 height(vec2f pos) const;
    /// Of the triangle at this place. Straight up outside of the field.
    [[nodiscard]] vec3f normal(vec2f pos) const;
    /// Distance along the ray to the ground. 0 when it starts below.
    [[nodiscard]] std::optional<f32> raycast(const Ray3f& ray) const;

    /// Changes the heights of a rectangle of corners, for example for a crater. Corners outside of the field are left out.
    void set(const Recti& corners, std::span<const f32> heights);
    /// The corners inside of an area of the map, for set().
    [[nodiscard]] Recti cornersIn(const Rectf& area) const;
    [[nodiscard]] vec2f cornerPos(vec2i corner) const { return ci_.origin + (vec2f{corner} * ci_.cell); }

    [[nodiscard]] const CI& info() const { return ci_; }
    /// Row by row, x first.
    [[nodiscard]] std::span<const f32> heights() const { return heights_; }

  private:
    struct Cell;

    /// Cells outside have the heights of the border.
    [[nodiscard]] Cell cellAt(vec2i cell) const;
    /// A place in cells from the first corner. As f64, or a map far away from 0 gets steps.
    [[nodiscard]] vec2d toCells(vec2d pos) const { return (pos - vec2d{ci_.origin}) / as<f64>(ci_.cell); }
    /// After the heights of these corners have changed.
    void updateBlocks(vec2i first, vec2i last);

  private:
    CI ci_;
    std::vector<f32> heights_ = std::vector<f32>(4);
    // The largest height in each block of cells, so a ray can skip what lies below it.
    vec2i block_count_{1, 1};
    std::vector<f32> block_max_ = std::vector<f32>(1);
};
}  // namespace mle
