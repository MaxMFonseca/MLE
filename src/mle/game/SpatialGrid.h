#pragma once

#include <array>
#include <optional>
#include <type_traits>
#include <vector>

#include "mle/math/Types2D.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// Who is near? Finds circles on the ground, among thousands that move all the time.
///
/// grid.set({.id = id, .pos = pos, .radius = 0.4F, .layers = ENEMY});
/// grid.along(arrow.last_pos, arrow.pos, arrow.radius, ENEMY, [&](const SpatialGrid::Thing& enemy, f32 /*distance*/) {
///     if (!std::ranges::contains(arrow.hits, enemy.id)) {  // It needs several steps to fly through him.
///         arrow.hits.push_back(enemy.id);
///         hit(enemy.id);
///     }
///     return arrow.hits.size() < 3;
/// });
///
/// A search finds a thing when it reaches its edge. fn may change the grid and search again: what it removes does not come any more, and what
/// it adds belongs to the next search.
/// The same calls on a new or cleared grid give the same answers in the same order on every system. A large thing does not slow down searches
/// in other places. Several threads may search while nobody changes the grid.
class SpatialGrid final {
  public:
    struct Thing {
        u64 id = 0;  ///< Any number that the game chooses, for example an entity.
        vec2f pos{};
        f32 radius = 0.0F;
        u32 layers = 1;  ///< Bits. A search finds what has at least one of its own.
    };

    /// Cells only matter for the speed. Twice as wide as most things is good.
    explicit SpatialGrid(f32 cell = 2.0F) { clear(cell); }

    /// Adds a thing, or changes the one with this id. When the numbers make no sense, nothing changes and the log says so.
    void set(const Thing& thing);
    void remove(u64 id);
    /// Keeps the memory.
    void clear() { clear(cell_); }
    void clear(f32 cell);

    [[nodiscard]] usize size() const { return size_; }
    /// Null when it is not there. Valid until the grid changes.
    [[nodiscard]] const Thing* find(u64 id) const;

    // They call fn(thing) for all that they find. A bool from fn says whether to go on.

    template <typename F>
    void overlap(const Circle& area, u32 layers, const F& fn) const {
        tell(findIn(area, layers), [&](const Found& found) { return fn(found.thing); });
    }
    template <typename F>
    void inRect(const Rectf& area, u32 layers, const F& fn) const {
        tell(findIn(area, layers), [&](const Found& found) { return fn(found.thing); });
    }
    /// What a circle meets on its way, for projectiles and beams. It calls fn(thing, distance), the nearest one first. The circle goes this far
    /// until it touches the thing, and 0 if it does from the start.
    template <typename F>
    void along(vec2f from, vec2f to, f32 radius, u32 layers, const F& fn) const {
        tell(findAlong(from, to, radius, layers), [&](const Found& found) { return fn(found.thing, found.distance); });
    }

    /// The one with the nearest edge for which accept(thing) is true. The range can be infinite.
    template <typename F>
    [[nodiscard]] std::optional<Thing> nearest(vec2f pos, f32 range, u32 layers, const F& accept) const {
        std::optional<Thing> ret;
        // At first close by, because there is often something.
        for (f32 begin = -inf<f32>(); !ret && begin < range;) {
            const f32 end = nextRange(begin, range);
            tell(findNear(pos, begin, end, layers), [&](const Found& found) {
                if (accept(found.thing)) {
                    ret = found.thing;
                }
                return !ret;
            });
            begin = end;
        }
        return ret;
    }
    [[nodiscard]] std::optional<Thing> nearest(vec2f pos, f32 range, u32 layers) const {
        return nearest(pos, range, layers, [](const Thing& /*thing*/) { return true; });
    }

  private:
    static constexpr u32 NONE = max<u32>();
    /// Cells of level n are 2^n times as wide as those of level 0. A thing is on the first level where it fits into a cell, and in the cell with
    /// its center, so it is never outside of it by more than half a cell. The last level is one cell for what is too large or too far away.
    static constexpr u32 LAST_LEVEL = 31;

    struct Node {
        Thing thing;
        u64 cell = 0;
        // Lists of the nodes in one bucket. In the list of free nodes there is only `next`.
        u32 next = NONE;
        u32 prev = NONE;
        u32 next_id = NONE;
        u64 added = 0;  // The value of added_ after it has come
    };
    struct Found {
        Thing thing;
        f32 distance = 0.0F;
    };
    /// Each thread has one. A search puts its answers on top and takes them away again.
    struct Answers {
        std::vector<Found> list;
        u64 looked_at = 0;  // Cells and things, for tests
    };
    /// A rectangle on its way
    struct Sweep {
        vec2d from;
        vec2d to;
        vec2d half_size;

        /// The smallest and the largest x of the way while y is between these two
        [[nodiscard]] vec2d rangeOfX(f64 low, f64 high) const;
    };

    static Answers& answers();
    // They return where their answers begin.
    [[nodiscard]] usize findIn(const Circle& area, u32 layers) const;
    [[nodiscard]] usize findIn(const Rectf& area, u32 layers) const;
    [[nodiscard]] usize findAlong(vec2f from, vec2f to, f32 radius, u32 layers) const;
    [[nodiscard]] usize findNear(vec2f pos, f32 begin, f32 end, u32 layers) const;
    /// The nearest one first
    static void sort(usize begin);
    [[nodiscard]] f32 nextRange(f32 last, f32 range) const;
    /// distance(thing) is NaN when the thing is not an answer.
    template <typename F>
    void search(const Sweep& sweep, u32 layers, const F& distance) const;

    template <typename F>
    void tell(usize begin, const F& fn) const {
        auto& list = answers().list;
        const usize end = list.size();
        const u64 last_added = added_;
        for (usize i = begin; i < end; ++i) {
            const Found found = list[i];  // A copy, because the list gets longer when fn searches.
            const u32 index = indexOf(found.thing.id);
            if (index == NONE || nodes_[index].added > last_added) {
                continue;  // fn has removed it, and maybe there is another one with its id now.
            }
            if constexpr (std::is_void_v<decltype(fn(found))>) {
                fn(found);
            } else if (!fn(found)) {
                break;
            }
        }
        list.resize(begin);
    }

    [[nodiscard]] u64 cellOf(const Thing& thing) const;
    /// The first node of a list
    [[nodiscard]] u32& firstIn(u64 cell);
    [[nodiscard]] u32& firstWith(u64 id);
    [[nodiscard]] u32 indexOf(u64 id) const;
    void link(u32 index);
    void unlink(u32 index);
    void grow();

  private:
    f32 cell_ = 0.0F;
    usize size_ = 0;
    u64 added_ = 0;  // How many have ever come
    std::vector<Node> nodes_;
    u32 free_ = NONE;  // A node without a thing
    // The first node for every hash
    std::vector<u32> by_cell_;
    std::vector<u32> by_id_;
    std::array<u32, LAST_LEVEL + 1> level_sizes_{};
    u32 levels_ = 0;  // Bits of those with things
};
}  // namespace mle
