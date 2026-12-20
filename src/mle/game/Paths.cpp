#include "Paths.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ranges>

#include "mle/core/Assert.h"

namespace mle {
namespace {
// Whole numbers, so that no computer rounds in another way: 577 / 408 is the square root of 2, to 0.0002 %.
constexpr u32 STRAIGHT = 408;
constexpr u32 DIAGONAL = 577;
constexpr std::array<vec2i, 8> STEPS{vec2i{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
constexpr f32 TOUCH = 0.001F;    // Of a cell. Who only touches something still fits.
constexpr usize MAX_BODIES = 8;  // Different radii
constexpr int AHEAD = 8;         // So many cells of a flow somebody looks at, to go straight there.
constexpr f32 BESIDE = 8.0F;     // To end a cell away from the place is as bad as a way of so many cells.

f32 distanceToBox(vec2f p, vec2f begin, vec2f end) {
    return glm::length(glm::max(glm::max(begin - p, p - end), vec2f{0.0F}));
}
f32 distanceToLine(vec2f p, vec2f a, vec2f b) {
    const vec2f way = b - a;
    const f32 length = glm::dot(way, way);
    return glm::distance(p, a + (way * (length > 0.0F ? std::clamp(glm::dot(p - a, way) / length, 0.0F, 1.0F) : 0.0F)));
}
/// The part of a line, from 0 to 1, that is between two values of one axis. When x is larger than y there is none.
vec2f partBetween(f32 from, f32 way, f32 begin, f32 end) {
    if (std::abs(way) < 1e-6F) {
        return from >= begin && from <= end ? vec2f{0.0F, 1.0F} : vec2f{1.0F, 0.0F};
    }
    const f32 a = (begin - from) / way;
    const f32 b = (end - from) / way;
    return {std::max(0.0F, std::min(a, b)), std::min(1.0F, std::max(a, b))};
}
/// Between a line and a box
bool isCloser(vec2f a, vec2f b, vec2f begin, vec2f end, f32 distance) {
    const vec2f x = partBetween(a.x, b.x - a.x, begin.x, end.x);
    const vec2f y = partBetween(a.y, b.y - a.y, begin.y, end.y);
    return std::max(x.x, y.x) < std::min(x.y, y.y) || distanceToBox(a, begin, end) < distance || distanceToBox(b, begin, end) < distance ||
           std::ranges::any_of(
               std::array{begin, end, vec2f{begin.x, end.y}, vec2f{end.x, begin.y}}, [&](vec2f p) { return distanceToLine(p, a, b) < distance; });
}
/// Never the same number twice, so a flow does not take another grid for its own.
u64 newVersion() {
    static std::atomic<u64> last = 0;
    return ++last;
}
bool isPlace(vec2f pos) {
    return std::isfinite(pos.x) && std::isfinite(pos.y);
}
}  // namespace

PathGrid::PathGrid(vec2i first, vec2i size, f32 cell) :
    first_(first),
    size_(glm::max(size, vec2i{1})),
    cell_(cell),
    version_(newVersion()),
    blocked_(as<usize>(size_.x) * as<usize>(size_.y)),
    visits_(blocked_.size() + 1) {
    MLE_ASSERT(cell > 0.0F, "a cell needs a size");
}

bool PathGrid::isInside(vec2i cell) const {
    return cell.x >= first_.x && cell.y >= first_.y && cell.x - first_.x < size_.x && cell.y - first_.y < size_.y;
}

vec2i PathGrid::cellAt(vec2f pos) const {
    constexpr f32 FAR = 1e9F;
    return isPlace(pos) ? vec2i{glm::clamp(glm::floor(pos / cell_), vec2f{-FAR}, vec2f{FAR})} : first_ - 1;
}

void PathGrid::block(vec2i cell, bool is_blocked) {
    if (isInside(cell) && isBlocked(cell) != is_blocked) {
        blocked_[numberOf(cell)] = is_blocked ? 1 : 0;
        version_ = newVersion();
    }
}

bool PathGrid::isFree(vec2f from, vec2f to, f32 radius) const {
    const f32 room = std::max(TOUCH * cell_, radius - (TOUCH * cell_));  // Never 0: nobody slips through between two corners.
    const vec2f least = glm::min(from, to) - room - (vec2f{first_} * cell_);
    const vec2f rest = (vec2f{first_ + size_} * cell_) - glm::max(from, to) - room;
    if (!isInside(cellAt(from)) || !isInside(cellAt(to)) || std::min({least.x, least.y, rest.x, rest.y}) < 0.0F) {
        return false;
    }
    const f32 low = std::min(from.y, to.y) - room;
    const f32 high = std::max(from.y, to.y) + room;
    // Row by row, and in each one only the cells close to the line
    for (int y = cellAt({from.x, low}).y; y <= cellAt({from.x, high}).y; ++y) {
        const f32 begin = as<f32>(y) * cell_;
        const vec2f part = partBetween(from.y, to.y - from.y, begin - room, begin + cell_ + room);
        if (part.x > part.y) {
            continue;
        }
        const f32 a = std::lerp(from.x, to.x, part.x);
        const f32 b = std::lerp(from.x, to.x, part.y);
        const int last = cellAt({std::max(a, b) + room, begin}).x;
        for (int x = cellAt({std::min(a, b) - room, begin}).x; x <= last; ++x) {
            const vec2f corner = vec2f(x, y) * cell_;
            if (isBlocked({x, y}) && isCloser(from, to, corner, corner + cell_, room)) {
                return false;
            }
        }
    }
    return true;
}

PathGrid::Body& PathGrid::bodyOf(f32 radius) {
    const auto found = std::ranges::find(bodies_, radius, &Body::radius);
    if (found != bodies_.end()) {
        return *found;
    }
    if (bodies_.size() == MAX_BODIES) {
        bodies_.erase(bodies_.begin());
    }
    return bodies_.emplace_back(radius, std::vector<Ways>(blocked_.size()));
}

const PathGrid::Ways& PathGrid::waysFrom(Body& body, u32 number) const {
    Ways& ret = body.ways[number];
    if (ret.version == version_) {
        return ret;
    }
    const vec2i cell = cellOf(number);
    const vec2f from = middle(cell);
    ret = {.version = version_, .fits = isFree(from, from, body.radius)};
    for (usize i = 0; ret.fits && i < STEPS.size(); ++i) {
        const vec2f to = middle(cell + STEPS.at(i));
        ret.open |= as<u8>(isFree(from, to, body.radius) ? 1U << i : 0U);
    }
    return ret;
}

void PathGrid::around(vec2f pos, f32 radius, const auto& is_wanted, const auto& take) const {
    const vec2i cell = cellAt(pos);
    if (isFree(middle(cell), middle(cell), radius)) {
        if (is_wanted(numberOf(cell), 0U)) {
            take(numberOf(cell), 0U);
        }
        return;
    }
    const bool is_in_something = isBlocked(cell);
    // The middle of the cell is a little away, so somebody can stand well where it is too narrow. Whom others have pushed has to get out somehow.
    const f32 room = isFree(pos, pos, radius) ? radius - (cell_ * 0.5F) : 0.0F;
    const int rings = 2 + (2 * as<int>(std::ceil(std::clamp(radius / cell_, 0.0F, 16.0F))));
    for (int y = -rings; y <= rings; ++y) {
        for (int x = -rings; x <= rings; ++x) {
            const vec2i other = cell + vec2i{x, y};
            if (isBlocked(other)) {
                continue;
            }
            const auto cost = as<u32>(glm::distance(middle(other), pos) / cell_ * BESIDE * as<f32>(STRAIGHT));
            // Not one behind a wall
            if (is_wanted(numberOf(other), cost) && (is_in_something || isFree(pos, middle(other), room))) {
                take(numberOf(other), cost);
            }
        }
    }
}

u32 PathGrid::costBetween(vec2i a, vec2i b) {
    const vec2i way = glm::abs(a - b);
    const auto shorter = as<u32>(std::min(way.x, way.y));
    return (shorter * DIAGONAL) + ((as<u32>(std::max(way.x, way.y)) - shorter) * STRAIGHT);
}

namespace {
/// Of two that cost the same, the one with the smaller number comes first.
constexpr auto COMES_LATER = [](const auto& a, const auto& b) { return a.cost != b.cost ? a.cost > b.cost : a.cell > b.cell; };
}  // namespace

void PathGrid::push(u32 cost, u32 cell) {
    waiting_.push_back({.cost = cost, .cell = cell});
    std::ranges::push_heap(waiting_, COMES_LATER);
}

u32 PathGrid::pop() {
    std::ranges::pop_heap(waiting_, COMES_LATER);
    const u32 ret = waiting_.back().cell;
    waiting_.pop_back();
    return ret;
}

bool PathGrid::search(Body& body, vec2f from, vec2f to, u32 effort) {
    if (++search_ == 0) {
        std::ranges::fill(visits_, Visit{});
        search_ = 1;
    }
    const auto fits = [&](u32 number, u32 /*cost*/) { return waysFrom(body, number).fits; };
    ends_.clear();
    around(to, body.radius, fits, [&](u32 number, u32 cost) { ends_.push_back({.cost = cost, .cell = number}); });
    if (ends_.empty()) {
        return false;
    }
    const auto there = as<u32>(blocked_.size());  // Not a cell, but the place itself
    const vec2i goal = cellAt(to);
    waiting_.clear();
    const auto visit = [&](u32 number, u32 cost, u32 before) {
        Visit& next = visits_[number];
        if (next.search != search_ || (!next.is_done && cost < next.cost)) {
            next = {.search = search_, .cost = cost, .from = before};
            push(cost + (number == there ? 0 : costBetween(cellOf(number), goal)), number);
        }
    };
    around(from, body.radius, fits, [&](u32 number, u32 cost) { visit(number, cost, number); });
    for (u32 looked = 0; !waiting_.empty() && looked < effort;) {
        const u32 now = pop();
        if (now == there) {
            return true;
        }
        if (visits_[now].is_done) {
            continue;  // There was a shorter way to it.
        }
        visits_[now].is_done = true;
        ++looked;
        const u32 cost = visits_[now].cost;
        if (const auto end = std::ranges::find(ends_, now, &Waiting::cell); end != ends_.end()) {
            visit(there, cost + end->cost, now);
        }
        const u8 open = waysFrom(body, now).open;
        for (usize i = 0; i < STEPS.size(); ++i) {
            if ((open & (1U << i)) != 0) {
                visit(numberOf(cellOf(now) + STEPS.at(i)), cost + (i < 4 ? STRAIGHT : DIAGONAL), now);
            }
        }
    }
    return false;
}

bool PathGrid::find(vec2f from, vec2f to, f32 radius, std::vector<vec2f>& way, u32 effort) {
    way.clear();
    if (!isPlace(from) || !isPlace(to) || !std::isfinite(radius)) {
        return false;
    }
    if (isFree(from, to, radius)) {
        way.push_back(to);
        return true;
    }
    if (!search(bodyOf(radius), from, to, effort)) {
        return false;
    }
    cells_.clear();
    u32 now = visits_.back().from;
    if (isFree(middleOf(now), to, radius)) {
        cells_.push_back(to);
    }
    cells_.push_back(middleOf(now));
    while (visits_[now].from != now) {
        now = visits_[now].from;
        cells_.push_back(middleOf(now));
    }
    // Straight on as far as it goes, and there is the next corner.
    vec2f corner = from;
    vec2f last = cells_.back();
    for (const vec2f& place : cells_ | std::views::reverse | std::views::drop(1)) {
        if (!isFree(corner, place, radius)) {
            way.push_back(last);
            corner = last;
        }
        last = place;
    }
    way.push_back(last);
    return true;
}

void PathGrid::flowTo(vec2f to, f32 radius, PathFlow& flow) {
    if (!isPlace(to) || !std::isfinite(radius)) {
        flow = {};
        return;
    }
    const vec2i goal = cellAt(to);
    flow.to_ = to;
    if (flow.version_ == version_ && flow.radius_ == radius && flow.cell_ == goal) {
        return;
    }
    flow.version_ = version_;
    flow.radius_ = radius;
    flow.cell_ = goal;
    flow.costs_.assign(blocked_.size(), NONE);
    flow.next_.assign(blocked_.size(), NONE);
    waiting_.clear();
    Body& body = bodyOf(radius);
    const auto fits = [&](u32 number, u32 /*cost*/) { return waysFrom(body, number).fits; };
    // From the middle, so that it does not matter where in its cell the place was when somebody asked for the first time
    around(middle(goal), radius, fits, [&](u32 number, u32 cost) {
        flow.costs_[number] = cost;
        flow.next_[number] = number;
        push(cost, number);
    });
    while (!waiting_.empty()) {
        const u32 waited = waiting_.front().cost;
        const u32 now = pop();
        if (waited != flow.costs_[now]) {
            continue;
        }
        const u8 open = waysFrom(body, now).open;
        for (usize i = 0; i < STEPS.size(); ++i) {
            if ((open & (1U << i)) == 0) {
                continue;
            }
            const u32 other = numberOf(cellOf(now) + STEPS.at(i));
            const u32 cost = waited + (i < 4 ? STRAIGHT : DIAGONAL);
            if (cost < flow.costs_[other]) {
                flow.costs_[other] = cost;
                flow.next_[other] = now;
                push(cost, other);
            }
        }
    }
}

u32 PathGrid::beginOf(const PathFlow& flow, vec2f from) const {
    u32 ret = NONE;
    if (!isPlace(from) || flow.costs_.size() != blocked_.size()) {
        return ret;
    }
    u32 least = NONE;
    around(
        from, flow.radius_, [&](u32 number, u32 cost) { return flow.costs_[number] != NONE && flow.costs_[number] + cost < least; },
        [&](u32 number, u32 cost) {
            ret = number;
            least = flow.costs_[number] + cost;
        });
    return ret;
}

vec2f PathGrid::placeOf(const PathFlow& flow, u32 number) const {
    const vec2f ret = middleOf(number);
    return flow.next_[number] == number && isFree(ret, flow.to_, flow.radius_) ? flow.to_ : ret;
}

std::optional<vec2f> PathGrid::next(const PathFlow& flow, vec2f from) const {
    u32 now = beginOf(flow, from);
    if (now == NONE) {
        return std::nullopt;
    }
    vec2f ret = placeOf(flow, now);
    for (int i = 0; i < AHEAD && flow.next_[now] != now; ++i) {
        now = flow.next_[now];
        const vec2f place = placeOf(flow, now);
        if (!isFree(from, place, flow.radius_)) {
            break;
        }
        ret = place;
    }
    return ret;
}

std::optional<vec2f> PathGrid::endOf(const PathFlow& flow, vec2f from) const {
    u32 now = beginOf(flow, from);
    if (now == NONE) {
        return std::nullopt;
    }
    while (flow.next_[now] != now) {
        now = flow.next_[now];
    }
    return placeOf(flow, now);
}
}  // namespace mle
