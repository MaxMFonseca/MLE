#pragma once

#include <span>
#include <vector>

#include "mle/math/Types2D.h"
#include "mle/utils/Types.h"

namespace mle {
/// Who is near? Finds circles on the ground, among thousands that are put in anew for each step.
///
/// grid.clear(2.0F);
/// grid.add(goblin.pos, goblin.radius);  // Number 0
/// grid.add(wolf.pos, wolf.radius);      // Number 1
/// for (const u32 number : grid.along(arrow.last_pos, arrow.pos, arrow.radius)) { ... }
///
/// The same calls after clear() give the same answers in the same order on every system. A large circle does not slow down searches in other
/// places. All numbers have to be finite.
class SpatialGrid final {
  public:
    /// Keeps the memory. Cells only matter for the speed: twice as wide as most circles is good.
    void clear(f32 cell);
    void add(vec2f pos, f32 radius);

    // The numbers of those that touch it. Valid until the next search.

    [[nodiscard]] std::span<const u32> at(const Circle& area) { return along(area.center(), area.center(), area.radius()); }
    /// What a circle meets on its way
    [[nodiscard]] std::span<const u32> along(vec2f from, vec2f to, f32 radius);

  private:
    static constexpr u32 NONE = max<u32>();
    /// Cells of level n are 2^n times as wide as those of level 0. A circle is on the first level where it fits into a cell, and in the cell with
    /// its center, so it is never outside of it by more than half a cell. The last level is one cell for what is too large or too far away.
    static constexpr u32 LAST_LEVEL = 31;

    struct Node {
        vec2f pos;
        f32 radius = 0.0F;
        u32 next = NONE;  // In the same bucket
        u64 cell = 0;
    };

    [[nodiscard]] u64 cellOf(vec2f pos, f32 radius) const;
    void link(u32 number);

    f32 cell_ = 1.0F;
    std::vector<Node> nodes_;
    std::vector<u32> first_;  // The first node of each bucket of cells
    u32 levels_ = 0;          // Bits of those with circles
    std::vector<u32> found_;
    u64 looked_at_ = 0;  // Cells and circles, for tests
};
}  // namespace mle
