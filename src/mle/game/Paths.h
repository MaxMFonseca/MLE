#pragma once

#include <array>
#include <limits>
#include <optional>
#include <vector>

#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// The way of everybody to one place, see PathGrid::flowTo()
class PathFlow final {
  private:
    friend class PathGrid;

    vec2f to_{0.0F};
    vec2i cell_{0};  // The one of `to_`
    f32 radius_ = -1.0F;
    u64 version_ = 0;
    std::vector<u32> costs_;  // From each cell to the goal
    std::vector<u32> next_;   // The cell after this one. The last one has itself.
};

/// Where somebody can walk on the ground, and the ways around everything else. Cell (0, 0) begins at the origin of the world, and what is outside of the
/// grid is blocked.
///
/// PathGrid paths{{-30, -30}, {60, 60}, 1.0F};
/// paths.block(cell);                                    // A house. With false it is gone again.
/// if (paths.find(goblin.pos, door, 0.4F, goblin.way)) { ... }
///
/// The same questions have the same answers on every computer. A grid remembers something for each radius, so use few different ones, and only one
/// thread at a time.
class PathGrid final {
  public:
    PathGrid(vec2i first, vec2i size, f32 cell);

    void block(vec2i cell, bool is_blocked = true);
    [[nodiscard]] bool isBlocked(vec2i cell) const { return !isInside(cell) || blocked_[numberOf(cell)] != 0; }
    [[nodiscard]] vec2i cellAt(vec2f pos) const;
    [[nodiscard]] vec2f middle(vec2i cell) const { return (vec2f{cell} + 0.5F) * cell_; }
    /// Somebody of this radius can go straight from one place to the other.
    [[nodiscard]] bool isFree(vec2f from, vec2f to, f32 radius) const;

    /// The corners of a short way for somebody of this radius. The last one is `to`, or the nearest place beside it that has enough room. False: there
    /// is no way, or it needs a look at more than `effort` cells. Then `way` is empty.
    [[nodiscard]] bool find(vec2f from, vec2f to, f32 radius, std::vector<vec2f>& way, u32 effort = 4096);

    /// For many who want to go to the same place. Call it in every step: it only calculates something when the place is in another cell, or the grid has
    /// changed.
    void flowTo(vec2f to, f32 radius, PathFlow& flow);
    /// The place to which somebody goes straight now, or nothing when there is no way from here.
    [[nodiscard]] std::optional<vec2f> next(const PathFlow& flow, vec2f from) const;
    /// Where the way from here ends: at the place itself, or at one beside it that has enough room
    [[nodiscard]] std::optional<vec2f> endOf(const PathFlow& flow, vec2f from) const;

  private:
    static constexpr u32 NONE = std::numeric_limits<u32>::max();

    struct Ways {
        u64 version = 0;  // Of the grid, when somebody has looked
        u8 open = 0;      // A bit for each of the neighbors
        bool fits = false;
    };
    struct Body {
        f32 radius = 0.0F;
        std::vector<Ways> ways;  // For each cell
    };
    struct Visit {
        u32 search = 0;  // It counts only for this one.
        u32 cost = 0;
        u32 from = 0;
        bool is_done = false;
    };
    struct Waiting {
        u32 cost = 0;
        u32 cell = 0;
    };

    [[nodiscard]] bool isInside(vec2i cell) const;
    [[nodiscard]] u32 numberOf(vec2i cell) const { return as<u32>(cell.x - first_.x) + (as<u32>(cell.y - first_.y) * as<u32>(size_.x)); }
    [[nodiscard]] vec2i cellOf(u32 number) const { return first_ + vec2i{number % as<u32>(size_.x), number / as<u32>(size_.x)}; }
    [[nodiscard]] vec2f middleOf(u32 number) const { return middle(cellOf(number)); }
    [[nodiscard]] Body& bodyOf(f32 radius);
    const Ways& waysFrom(Body& body, u32 number) const;
    /// Calls `take` with the cell of this place, or where somebody does not fit in it, with those around it that can be reached straight from here, and
    /// with what it costs to get there. `is_wanted` has the same arguments, and saves a slow look at the others.
    void around(vec2f pos, f32 radius, const auto& is_wanted, const auto& take) const;
    /// The cell in which a way begins, or NONE
    [[nodiscard]] u32 beginOf(const PathFlow& flow, vec2f from) const;
    [[nodiscard]] vec2f placeOf(const PathFlow& flow, u32 number) const;
    /// The least it can cost
    [[nodiscard]] static u32 costBetween(vec2i a, vec2i b);
    void push(u32 cost, u32 cell);
    u32 pop();
    /// False: there is no way. Else visits_ knows the way back, from the last one of them, which is for `to`, to one that has itself.
    bool search(Body& body, vec2f from, vec2f to, u32 effort);

  private:
    vec2i first_;
    vec2i size_;
    f32 cell_;
    u64 version_;  // Another number after each change, and in each grid
    std::vector<u8> blocked_;
    std::vector<Body> bodies_;
    std::vector<Visit> visits_;
    u32 search_ = 0;
    std::vector<Waiting> waiting_;  // A heap
    std::vector<Waiting> ends_;     // The cells from which somebody can go to the place, and what that costs
    std::vector<vec2f> cells_;      // The way through the middles
};
}  // namespace mle
