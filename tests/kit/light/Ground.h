#pragma once

#include <functional>
#include <vector>

#include "mle/utils/Types.h"

namespace mle::light {
/// The height of the ground. Between the points of a grid it is interpolated, and rays hit exactly that surface.
/// Flat at height 0 outside of the grid, and everywhere without one.
class Ground final {
  public:
    Ground() = default;
    /// The grid goes from -extent to extent, with a point every `cell` units.
    explicit Ground(const std::function<f32(vec2f)>& height, f32 extent = 48.0F, f32 cell = 0.25F);

    [[nodiscard]] f32 height(vec2f pos) const;
    [[nodiscard]] vec3f normal(vec2f pos) const;
    /// How often dir fits between the origin and the ground. Infinite when the ray does not hit it before t_max.
    [[nodiscard]] f32 intersect(vec3f origin, vec3f dir, f32 t_max) const;

  private:
    /// Height inside a cell for u and v from 0 to 1: base + u * along_x + v * along_y + u * v * twist
    struct Patch {
        f32 base, along_x, along_y, twist;
    };
    [[nodiscard]] Patch patch(vec2i cell) const;
    /// The cell around a place and the position in it.
    [[nodiscard]] std::pair<vec2i, vec2f> locate(vec2f pos) const;
    [[nodiscard]] f32 march(vec3f origin, vec3f dir, f32 begin, f32 end) const;

  private:
    f32 extent_ = 0.0F;
    f32 cell_ = 1.0F;
    f32 highest_ = 0.0F;
    i32 cells_ = 0;  // Along one side
    std::vector<f32> heights_;
};
}  // namespace mle::light
