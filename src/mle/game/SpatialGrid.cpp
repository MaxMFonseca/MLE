#include "SpatialGrid.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <tuple>
#include <utility>

#include "mle/core/Logger.h"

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
usize cellBucket(u64 cell, usize count) {
    constexpr u64 ROW = 0x9e3779b1;
    constexpr u64 LEVEL = 0x85ebca77;
    return as<usize>(cell + ((cell >> COORD_BITS) * ROW) + (levelOf(cell) * LEVEL)) & (count - 1);
}
usize idBucket(u64 id, usize count) {
    constexpr u64 GOLDEN = 0x9e3779b97f4a7c15;  // Only the highest bits of the product depend on all bits of the id.
    return as<usize>((id * GOLDEN) >> (64U - as<u32>(std::countr_zero(count))));
}

bool usable(const SpatialGrid::Thing& thing) {
    if (std::isfinite(thing.pos.x) && std::isfinite(thing.pos.y) && thing.radius >= 0.0F && thing.radius <= max<f32>()) {
        return true;
    }
    MLE_W_EVERY(1s, "SpatialGrid: the thing {} at {} with a radius of {} is left out", thing.id, thing.pos, thing.radius);
    return false;
}
bool usable(vec2f pos, f32 radius) {
    if (std::isfinite(pos.x) && std::isfinite(pos.y) && radius >= 0.0F) {
        return true;
    }
    MLE_W_EVERY(1s, "SpatialGrid: a search at {} with a radius of {} finds nothing", pos, radius);
    return false;
}
}  // namespace

void SpatialGrid::clear(f32 cell) {
    MLE_CHECK(cell > 0.0F && std::isfinite(cell), "SpatialGrid: {} is no width for a cell", cell);
    cell_ = cell;
    size_ = 0;
    nodes_.clear();
    free_ = NONE;
    // They grow again like those of a new grid, because that changes the order of the answers.
    by_cell_.clear();
    by_id_.clear();
    level_sizes_ = {};
    levels_ = 0;
}

void SpatialGrid::set(const Thing& thing) {
    if (!usable(thing)) {
        return;
    }
    const u64 cell = cellOf(thing);
    u32 index = indexOf(thing.id);
    if (index == NONE) {
        if (free_ == NONE) {
            if (nodes_.size() == by_id_.size()) {
                grow();
            }
            free_ = as<u32>(nodes_.size());
            nodes_.emplace_back();
        }
        index = std::exchange(free_, nodes_[free_].next);
        nodes_[index].next_id = std::exchange(firstWith(thing.id), index);
        nodes_[index].added = ++added_;
        ++size_;
    } else if (nodes_[index].cell == cell) {
        nodes_[index].thing = thing;
        return;
    } else {
        unlink(index);
    }
    nodes_[index].thing = thing;
    nodes_[index].cell = cell;
    link(index);
}

void SpatialGrid::remove(u64 id) {
    const u32 index = indexOf(id);
    if (index == NONE) {
        return;
    }
    unlink(index);
    u32* at = &firstWith(id);
    while (*at != index) {
        at = &nodes_[*at].next_id;
    }
    *at = nodes_[index].next_id;
    nodes_[index] = {.thing = {.layers = 0}, .next = std::exchange(free_, index)};  // Without layers nobody finds it.
    --size_;
}

const SpatialGrid::Thing* SpatialGrid::find(u64 id) const {
    const u32 index = indexOf(id);
    return index == NONE ? nullptr : &nodes_[index].thing;
}

u32 SpatialGrid::indexOf(u64 id) const {
    u32 index = by_id_.empty() ? NONE : by_id_[idBucket(id, by_id_.size())];
    while (index != NONE && nodes_[index].thing.id != id) {
        index = nodes_[index].next_id;
    }
    return index;
}

u32& SpatialGrid::firstWith(u64 id) {
    return by_id_[idBucket(id, by_id_.size())];
}

u32& SpatialGrid::firstIn(u64 cell) {
    return by_cell_[cellBucket(cell, by_cell_.size())];
}

u64 SpatialGrid::cellOf(const Thing& thing) const {
    u32 level = 0;
    f64 width = cell_;
    while (width < 2.0 * thing.radius && level < LAST_LEVEL) {
        width *= 2.0;
        ++level;
    }
    const vec2d at = vec2d{thing.pos} / width;
    if (level == LAST_LEVEL || std::max(std::abs(at.x), std::abs(at.y)) >= CELLS_PER_SIDE) {
        return cellKey(LAST_LEVEL, {0, 0});
    }
    return cellKey(level, {toCell(at.x), toCell(at.y)});
}

void SpatialGrid::link(u32 index) {
    Node& node = nodes_[index];
    node.prev = NONE;
    node.next = std::exchange(firstIn(node.cell), index);
    if (node.next != NONE) {
        nodes_[node.next].prev = index;
    }
    const u32 level = levelOf(node.cell);
    ++level_sizes_[level];
    levels_ |= bit(level);
}

void SpatialGrid::unlink(u32 index) {
    const Node& node = nodes_[index];
    (node.prev == NONE ? firstIn(node.cell) : nodes_[node.prev].next) = node.next;
    if (node.next != NONE) {
        nodes_[node.next].prev = node.prev;
    }
    const u32 level = levelOf(node.cell);
    if (--level_sizes_[level] == 0) {
        levels_ &= ~bit(level);
    }
}

void SpatialGrid::grow() {
    const usize count = std::max<usize>(64, 2 * by_id_.size());
    nodes_.reserve(count);
    by_id_.assign(count, NONE);
    by_cell_.assign(4 * count, NONE);  // Most cells that a search looks at are empty, and so are most of these.
    level_sizes_ = {};
    for (u32 i = 0; i < nodes_.size(); ++i) {
        nodes_[i].next_id = std::exchange(firstWith(nodes_[i].thing.id), i);
        link(i);
    }
}

SpatialGrid::Answers& SpatialGrid::answers() {
    thread_local Answers answers;
    return answers;
}

vec2d SpatialGrid::Sweep::rangeOfX(f64 low, f64 high) const {
    const vec2d way = to - from;
    // Where it comes in and where it leaves, from 0 to 1. It does not matter which one is first.
    const vec2d t = way.y == 0.0 ? vec2d{0.0, 1.0} : glm::clamp((vec2d{low, high} - from.y) / way.y, 0.0, 1.0);
    const vec2d x = from.x + (way.x * t);
    return {std::min(x.x, x.y), std::max(x.x, x.y)};
}

template <typename F>
void SpatialGrid::search(const Sweep& sweep, u32 layers, const F& distance) const {
    Answers& found = answers();
    const auto look_at = [&](const Node& node) {
        ++found.looked_at;
        if ((node.thing.layers & layers) != 0) {
            if (const f32 d = distance(node.thing); !std::isnan(d)) {
                found.list.push_back({.thing = node.thing, .distance = d});
            }
        }
    };
    const auto look_into = [&](u64 cell) {
        ++found.looked_at;
        for (u32 i = by_cell_[cellBucket(cell, by_cell_.size())]; i != NONE; i = nodes_[i].next) {
            if (nodes_[i].cell == cell) {
                look_at(nodes_[i]);
            }
        }
    };
    for (u32 levels = levels_; levels != 0; levels &= levels - 1) {
        const auto level = as<u32>(std::countr_zero(levels));
        if (level == LAST_LEVEL) {
            look_into(cellKey(LAST_LEVEL, {0, 0}));
            return;
        }
        const f64 width = as<f64>(cell_) * bit(level);
        // How far away the center of a thing can be. A bit more, because all of this is rounded.
        const vec2d reach = (sweep.half_size + (0.5 * width)) * 1.000001;
        const vec2d low = (glm::min(sweep.from, sweep.to) - reach) / width;
        const vec2d high = (glm::max(sweep.from, sweep.to) + reach) / width;
        const vec2i first{toCell(low.x), toCell(low.y)};
        const vec2i last{toCell(high.x), toCell(high.y)};
        if (as<f64>(last.x - first.x + 1) * as<f64>(last.y - first.y + 1) > as<f64>(nodes_.size())) {
            // More cells than things. The next levels have fewer cells, but this is fast too.
            for (const Node& node : nodes_) {
                if (levelOf(node.cell) >= level) {
                    look_at(node);
                }
            }
            return;
        }
        for (i32 y = first.y; y <= last.y; ++y) {
            // Only the part of the way that comes close to this row
            const vec2d x = sweep.rangeOfX((y * width) - reach.y, ((y + 1) * width) + reach.y);
            const u64 end = cellKey(level, {toCell((x.y + reach.x) / width), y});
            for (u64 cell = cellKey(level, {toCell((x.x - reach.x) / width), y}); cell <= end; ++cell) {
                look_into(cell);
            }
        }
    }
}

usize SpatialGrid::findIn(const Circle& area, u32 layers) const {
    const usize ret = answers().list.size();
    if (usable(area.center(), area.radius())) {
        const vec2d center{area.center()};
        search({.from = center, .to = center, .half_size = vec2d{area.radius()}}, layers, [&](const Thing& thing) {
            const f64 reach = as<f64>(area.radius()) + thing.radius;
            return glm::distance2(vec2d{thing.pos}, center) <= reach * reach ? 0.0F : nan<f32>();
        });
    }
    return ret;
}

usize SpatialGrid::findIn(const Rectf& area, u32 layers) const {
    const usize ret = answers().list.size();
    if (usable(area.min(), 0.0F) && usable(area.max(), 0.0F)) {
        const vec2d low{area.min()};
        const vec2d high{area.max()};
        const vec2d center = 0.5 * (low + high);
        search({.from = center, .to = center, .half_size = high - center}, layers, [&](const Thing& thing) {
            const vec2d pos{thing.pos};
            const f64 reach = thing.radius;
            return glm::distance2(pos, glm::clamp(pos, low, high)) <= reach * reach ? 0.0F : nan<f32>();
        });
    }
    return ret;
}

usize SpatialGrid::findAlong(vec2f from, vec2f to, f32 radius, u32 layers) const {
    const usize ret = answers().list.size();
    if (usable(from, radius) && usable(to, radius)) {
        const vec2d begin{from};
        const f64 length = glm::distance(begin, vec2d{to});
        const vec2d dir = length > 0.0 ? (vec2d{to} - begin) / length : vec2d{0.0};
        search({.from = begin, .to = vec2d{to}, .half_size = vec2d{radius}}, layers, [&](const Thing& thing) {
            const vec2d pos = vec2d{thing.pos} - begin;
            const f64 reach = as<f64>(radius) + thing.radius;
            if (glm::length2(pos) <= reach * reach) {
                return 0.0F;
            }
            const f64 closest = glm::dot(pos, dir);
            if (glm::distance2(pos, dir * std::clamp(closest, 0.0, length)) > reach * reach) {
                return nan<f32>();
            }
            // It touches a bit before it comes closest.
            const f64 before = std::sqrt(std::max(0.0, (reach * reach) - glm::distance2(pos, dir * closest)));
            return as<f32>(std::clamp(closest - before, 0.0, length));
        });
        sort(ret);
    }
    return ret;
}

usize SpatialGrid::findNear(vec2f pos, f32 begin, f32 end, u32 layers) const {
    const usize ret = answers().list.size();
    if (usable(pos, end)) {
        const vec2d center{pos};
        search({.from = center, .to = center, .half_size = vec2d{end}}, layers, [&](const Thing& thing) {
            const auto distance = as<f32>(glm::distance(vec2d{thing.pos}, center) - thing.radius);
            return distance > begin && distance <= end ? distance : nan<f32>();
        });
        sort(ret);
    }
    return ret;
}

void SpatialGrid::sort(usize begin) {
    std::ranges::sort(std::span{answers().list}.subspan(begin),
                      [](const Found& a, const Found& b) { return std::tie(a.distance, a.thing.id) < std::tie(b.distance, b.thing.id); });
}

f32 SpatialGrid::nextRange(f32 last, f32 range) const {
    const f32 next = std::max(0.5F * cell_, 2.0F * last);
    // When there are more cells than things, all of them are looked at anyway.
    const f32 cells = next / cell_;
    return cells * cells < as<f32>(size_) ? std::min(next, range) : range;
}
}  // namespace mle
