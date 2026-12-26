#include "SpatialGrid.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "mle/core/Logger.h"
#include "mle/utils/Utils.h"

namespace mle {
namespace {
constexpr u32 COORD_BITS = 29;
constexpr i32 CELLS_PER_SIDE = as<i32>(1U << (COORD_BITS - 1));  // Of 0, on every level

/// A cell as one number
u64 cellKey(u32 level, vec2i cell) {
    return (as<u64>(level) << (2 * COORD_BITS)) | (as<u64>(cell.y + CELLS_PER_SIDE) << COORD_BITS) | as<u64>(cell.x + CELLS_PER_SIDE);
}
u32 levelOf(u64 cell) {
    return as<u32>(cell >> (2 * COORD_BITS));
}

/// Rounds down, and what is too far away is in the last cell. std::floor() is slow without SSE 4.
i32 toCell(f64 v) {
    v = std::clamp(v, as<f64>(-CELLS_PER_SIDE), as<f64>(CELLS_PER_SIDE - 1));
    const auto i = as<i32>(v);
    return as<f64>(i) > v ? i - 1 : i;
}

/// `count` is a power of 2. Cells next to each other have buckets next to each other, so a search reads them in one go.
usize bucketOf(u64 cell, usize count) {
    constexpr u64 ROW = 0x9e3779b1;
    constexpr u64 LEVEL = 0x85ebca77;
    return as<usize>(cell + ((cell >> COORD_BITS) * ROW) + (levelOf(cell) * LEVEL)) & (count - 1);
}
}  // namespace

void SpatialGrid::clear(f32 cell) {
    MLE_CHECK(cell > 0.0F && std::isfinite(cell), "SpatialGrid: {} is no width for a cell", cell);
    cell_ = cell;
    nodes_.clear();
    first_.clear();  // They grow again like those of a new grid, because that changes the order of the answers.
    levels_ = 0;
}

void SpatialGrid::add(vec2f pos, f32 radius) {
    constexpr usize BUCKETS = 4;  // For each circle. Most cells that a search looks at are empty, and so are most of these.
    if (nodes_.size() * BUCKETS == first_.size()) {
        const usize count = std::max<usize>(64, 2 * nodes_.size());
        nodes_.reserve(count);
        first_.assign(count * BUCKETS, NONE);
        for (u32 i = 0; i < nodes_.size(); ++i) {
            link(i);
        }
    }
    nodes_.push_back({.pos = pos, .radius = radius, .cell = cellOf(pos, radius)});
    link(as<u32>(nodes_.size()) - 1);
}

u64 SpatialGrid::cellOf(vec2f pos, f32 radius) const {
    u32 level = 0;
    f64 width = cell_;
    while (width < 2.0 * radius && level < LAST_LEVEL) {
        width *= 2.0;
        ++level;
    }
    const vec2d at = vec2d{pos} / width;
    if (level == LAST_LEVEL || std::max(std::abs(at.x), std::abs(at.y)) >= CELLS_PER_SIDE) {
        return cellKey(LAST_LEVEL, {0, 0});
    }
    return cellKey(level, {toCell(at.x), toCell(at.y)});
}

void SpatialGrid::link(u32 number) {
    Node& node = nodes_[number];
    node.next = std::exchange(first_[bucketOf(node.cell, first_.size())], number);
    levels_ |= bit(levelOf(node.cell));
}

std::span<const u32> SpatialGrid::along(vec2f from, vec2f to, f32 radius) {
    const vec2d begin{from};
    const vec2d end{to};
    const f64 length = glm::distance(begin, end);
    const vec2d dir = length > 0.0 ? (end - begin) / length : vec2d{0.0};
    found_.clear();
    const auto look_at = [&](u32 number) {
        ++looked_at_;
        const vec2d pos = vec2d{nodes_[number].pos} - begin;
        const f64 reach = as<f64>(radius) + nodes_[number].radius;
        if (glm::distance2(pos, dir * std::clamp(glm::dot(pos, dir), 0.0, length)) <= reach * reach) {
            found_.push_back(number);
        }
    };
    const auto look_into = [&](u64 cell) {
        ++looked_at_;
        for (u32 i = first_[bucketOf(cell, first_.size())]; i != NONE; i = nodes_[i].next) {
            if (nodes_[i].cell == cell) {
                look_at(i);
            }
        }
    };
    /// The smallest and the largest x of the way while y is between these two
    const auto range_of_x = [&](f64 low, f64 high) {
        const vec2d way = end - begin;
        // Where it comes in and where it leaves, from 0 to 1. It does not matter which one is first.
        const vec2d t = way.y == 0.0 ? vec2d{0.0, 1.0} : glm::clamp((vec2d{low, high} - begin.y) / way.y, 0.0, 1.0);
        const vec2d x = begin.x + (way.x * t);
        return vec2d{std::min(x.x, x.y), std::max(x.x, x.y)};
    };
    for (u32 levels = levels_; levels != 0; levels &= levels - 1) {
        const auto level = as<u32>(std::countr_zero(levels));
        if (level == LAST_LEVEL) {
            look_into(cellKey(LAST_LEVEL, {0, 0}));
            break;
        }
        const f64 width = as<f64>(cell_) * bit(level);
        // How far away the center of a circle can be. A bit more, because all of this is rounded.
        const f64 reach = (radius + (0.5 * width)) * 1.000001;
        const vec2d low = (glm::min(begin, end) - reach) / width;
        const vec2d high = (glm::max(begin, end) + reach) / width;
        const vec2i first{toCell(low.x), toCell(low.y)};
        const vec2i last{toCell(high.x), toCell(high.y)};
        if (as<f64>(last.x - first.x + 1) * as<f64>(last.y - first.y + 1) > as<f64>(nodes_.size())) {
            // More cells than circles. The next levels have fewer cells, but this is fast too.
            for (u32 i = 0; i < nodes_.size(); ++i) {
                if (levelOf(nodes_[i].cell) >= level) {
                    look_at(i);
                }
            }
            break;
        }
        for (i32 y = first.y; y <= last.y; ++y) {
            // Only the part of the way that comes close to this row
            const vec2d x = range_of_x((y * width) - reach, ((y + 1) * width) + reach);
            const u64 last_cell = cellKey(level, {toCell((x.y + reach) / width), y});
            for (u64 cell = cellKey(level, {toCell((x.x - reach) / width), y}); cell <= last_cell; ++cell) {
                look_into(cell);
            }
        }
    }
    return found_;
}
}  // namespace mle
