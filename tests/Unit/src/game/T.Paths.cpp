#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "mle/game/Paths.h"
#include "mle/utils/RNG.h"

using namespace mle;

namespace {
constexpr u32 NONE = std::numeric_limits<u32>::max();

/// How much room is at this place, from every blocked cell and from the edge
f32 roomAt(const PathGrid& grid, vec2i first, vec2i size, f32 cell, vec2f pos) {
    const vec2f begin = vec2f{first} * cell;
    const vec2f end = vec2f{first + size} * cell;
    f32 ret = std::min({pos.x - begin.x, pos.y - begin.y, end.x - pos.x, end.y - pos.y});
    for (int y = first.y; y < first.y + size.y; ++y) {
        for (int x = first.x; x < first.x + size.x; ++x) {
            if (grid.isBlocked({x, y})) {
                const vec2f corner = vec2f(x, y) * cell;
                ret = std::min(ret, glm::length(glm::max(glm::max(corner - pos, pos - corner - cell), vec2f{0.0F})));
            }
        }
    }
    return ret;
}
f32 leastRoom(const PathGrid& grid, vec2i first, vec2i size, f32 cell, vec2f from, vec2f to) {
    f32 ret = 1e9F;
    const int steps = as<int>(glm::distance(from, to) / (cell * 0.1F)) + 1;
    for (int i = 0; i <= steps; ++i) {
        ret = std::min(ret, roomAt(grid, first, size, cell, glm::mix(from, to, as<f32>(i) / as<f32>(steps))));
    }
    return ret;
}
f32 lengthOf(vec2f from, const std::vector<vec2f>& way) {
    f32 ret = 0.0F;
    for (const vec2f& to : way) {
        ret += glm::distance(from, to);
        from = to;
    }
    return ret;
}
/// A wall at x = 0 with a hole that is `hole` cells high
PathGrid wall(int hole) {
    PathGrid grid{{-10, -10}, {20, 20}, 1.0F};
    for (int y = -10; y < 10; ++y) {
        grid.block({0, y}, y < 5 || y >= 5 + hole);
    }
    return grid;
}
}  // namespace

// Against one that looks at all cells again and again until nothing gets better, and at every point of the way
TEST(Paths, AsShortAsTheSlowSearchSays) {
    RNG rng{4};
    u32 found = 0;
    u32 refused = 0;
    for (int round = 0; round < 1000; ++round) {
        const vec2i first{as<int>(rng.rngf(-20.0F, 5.0F)), as<int>(rng.rngf(-20.0F, 5.0F))};
        const vec2i size{as<int>(rng.rngf(3.0F, 13.0F)), as<int>(rng.rngf(3.0F, 13.0F))};
        const f32 cell = rng.rngf() < 0.5F ? 1.0F : 0.4F;
        const f32 radius = cell * std::array{0.0F, 0.3F, 0.5F, 0.6F, 1.2F, 1.5F}.at(as<usize>(rng.rngf(0.0F, 5.99F)));
        PathGrid grid{first, size, cell};
        const f32 share = rng.rngf(0.0F, 0.6F);
        const auto count = as<usize>(size.x * size.y);
        for (usize i = 0; i < count; ++i) {
            grid.block(grid.cellOf(as<u32>(i)), rng.rngf() < share);
        }
        const auto from = as<u32>(rng.rngf(0.0F, as<f32>(count) - 0.01F));
        const auto to = as<u32>(rng.rngf(0.0F, as<f32>(count) - 0.01F));

        const f32 needed = radius - (0.002F * cell);
        std::vector<bool> fits(count);
        std::vector<u32> costs(count, NONE);
        for (usize i = 0; i < count; ++i) {
            fits[i] = roomAt(grid, first, size, cell, grid.middleOf(as<u32>(i))) >= needed && !grid.isBlocked(grid.cellOf(as<u32>(i)));
        }
        struct Step {
            usize from;
            usize to;
            u32 cost;
        };
        std::vector<Step> steps;
        for (usize i = 0; i < count * 9; ++i) {
            const vec2i step{as<int>(i % 9 % 3) - 1, as<int>(i % 9 / 3) - 1};
            const vec2i a = grid.cellOf(as<u32>(i / 9));
            const vec2i b = a + step;
            if (step != vec2i{0} && fits[i / 9] && grid.isInside(b) && fits[grid.numberOf(b)] && !grid.isBlocked({a.x, b.y}) && !grid.isBlocked({b.x, a.y}) &&
                leastRoom(grid, first, size, cell, grid.middle(a), grid.middle(b)) >= needed) {
                steps.emplace_back(i / 9, grid.numberOf(b), step.x != 0 && step.y != 0 ? 577U : 408U);
            }
        }
        costs[to] = fits[to] ? 0 : NONE;
        for (bool changes = fits[to]; std::exchange(changes, false);) {
            for (const auto& [a, b, cost] : steps) {
                if (costs[a] != NONE && costs[a] + cost < costs[b]) {
                    costs[b] = costs[a] + cost;
                    changes = true;
                }
            }
        }
        PathFlow flow;
        grid.flowTo(grid.middleOf(to), radius, flow);
        if (!fits[to] || !fits[from]) {
            continue;  // Another test is about them.
        }
        ASSERT_EQ(flow.costs_, costs) << round;

        std::vector<vec2f> way;
        const bool is_found = grid.find(grid.middleOf(from), grid.middleOf(to), radius, way);
        ASSERT_EQ(is_found, costs[from] != NONE) << round;
        ASSERT_EQ(grid.next(flow, grid.middleOf(from)).has_value(), is_found) << round;
        if (!is_found) {
            EXPECT_TRUE(way.empty());
            ++refused;
            continue;
        }
        ++found;
        auto& body = grid.bodyOf(radius);
        ASSERT_TRUE(grid.search(body, grid.middleOf(from), grid.middleOf(to), 4096));
        ASSERT_EQ(grid.visits_[to].cost, costs[from]) << round;
        ASSERT_EQ(way.back(), grid.middleOf(to));
        EXPECT_LE(lengthOf(grid.middleOf(from), way), (as<f32>(costs[from]) / 408.0F * cell) + 0.001F);
        vec2f last = grid.middleOf(from);
        for (const vec2f& corner : way) {
            ASSERT_GE(leastRoom(grid, first, size, cell, last, corner), radius - (0.01F * cell)) << round;
            last = corner;
        }
    }
    EXPECT_GT(found, 200);
    EXPECT_GT(refused, 20);
}

TEST(Paths, OnlyWhoFitsThroughTheHole) {
    std::vector<vec2f> way;
    PathGrid one = wall(1);
    EXPECT_TRUE(one.find({-5, 0}, {5, 0}, 0.4F, way));
    EXPECT_TRUE(one.find({-5, 0}, {5, 0}, 0.5F, way)) << "It only touches.";
    EXPECT_FALSE(one.find({-5, 0}, {5, 0}, 0.6F, way));
    EXPECT_TRUE(way.empty());
    PathGrid two = wall(2);
    EXPECT_FALSE(two.find({-5, 0}, {5, 0}, 0.6F, way)) << "Nobody walks between the cells.";
    PathGrid three = wall(3);
    EXPECT_TRUE(three.find({-5, 0}, {5, 0}, 0.6F, way));
    three.block({0, 6});
    EXPECT_FALSE(three.find({-5, 0}, {5, 0}, 0.6F, way)) << "It is built now.";
    three.block({0, 6}, false);
    EXPECT_TRUE(three.find({-5, 0}, {5, 0}, 0.6F, way));
}

TEST(Paths, StraightWhereNothingIsInTheWay) {
    std::vector<vec2f> way;
    PathGrid grid = wall(1);
    ASSERT_TRUE(grid.find({-9.3F, -9.1F}, {-1.2F, 4.4F}, 0.4F, way));
    EXPECT_EQ(way, (std::vector<vec2f>{{-1.2F, 4.4F}}));
    ASSERT_TRUE(grid.find({-5, 5.5F}, {5, 5.5F}, 0.4F, way));
    EXPECT_EQ(way.size(), 1U);
    ASSERT_TRUE(grid.find({-8, -8}, {8, -8}, 0.4F, way));
    EXPECT_LE(way.size(), 5U);
    EXPECT_EQ(way.back(), vec2f(8, -8));
    EXPECT_LT(lengthOf({-8, -8}, way), 34.0F) << "At least 32";
}

TEST(Paths, FromAndToPlacesWithoutRoom) {
    std::vector<vec2f> way;
    PathGrid grid = wall(3);
    // Somebody large whom others have pushed to the wall, and a house as the target
    ASSERT_TRUE(grid.find({-0.8F, -3.5F}, {0.5F, -7.5F}, 0.8F, way));
    EXPECT_GE(roomAt(grid, {-10, -10}, {20, 20}, 1.0F, way.back()), 0.79F);
    EXPECT_LT(glm::distance(way.back(), {0.5F, -7.5F}), 2.5F);
    // Never the cell on the other side
    ASSERT_TRUE(grid.find({1.05F, -3.5F}, {5, -3.5F}, 0.8F, way));
    EXPECT_LT(lengthOf({1.05F, -3.5F}, way), 6.0F);

    for (const vec2f nowhere : {vec2f{50, 0}, {std::nanf(""), 0}, {INFINITY, 0}, {-1e30F, 1e30F}}) {
        EXPECT_FALSE(grid.find({-5, 0}, nowhere, 0.4F, way));
        EXPECT_FALSE(grid.find(nowhere, {-5, 0}, 0.4F, way));
        PathFlow flow;
        grid.flowTo(nowhere, 0.4F, flow);
        EXPECT_FALSE(grid.next(flow, {-5, 0}).has_value());
        grid.flowTo({5, 0}, 0.4F, flow);
        EXPECT_FALSE(grid.next(flow, nowhere).has_value());
    }
}

// Only its own side counts, also when the other one is just as near.
TEST(Paths, WhereItIsTooNarrow) {
    std::vector<vec2f> way;
    PathGrid grid = wall(1);
    const vec2f hole{0.5F, 5.5F};
    for (const f32 side : {-1.0F, 1.0F}) {
        const vec2f from{0.5F + (side * 5.0F), 0.0F};
        ASSERT_TRUE(grid.find(from, hole, 0.6F, way)) << side;
        EXPECT_EQ(way.back(), vec2f(0.5F + side, 5.5F));
        PathFlow flow;
        grid.flowTo(hole, 0.6F, flow);
        EXPECT_TRUE(grid.next(flow, from).has_value()) << side;
        EXPECT_EQ(grid.endOf(flow, from), vec2f(0.5F + side, 5.5F));
        // And out of it again
        ASSERT_TRUE(grid.find(hole, from, 0.6F, way)) << side;
        grid.flowTo(from, 0.6F, flow);
        const auto out = grid.next(flow, hole);
        ASSERT_TRUE(out.has_value());
        EXPECT_GT((out->x - 0.5F) * side, 0.0F);
    }
    // Somebody who stands well does not look through a hole that is too narrow.
    PathFlow flow;
    grid.flowTo({5, 0}, 0.6F, flow);
    EXPECT_FALSE(grid.next(flow, {-0.5F, 5.5F}).has_value());
    EXPECT_FALSE(grid.next(flow, {-0.7F, 5.9F}).has_value());
    EXPECT_FALSE(grid.endOf(flow, {-0.5F, 5.5F}).has_value());
}

// It fits exactly between two walls, but the middles of the cells there are too close to one of them.
TEST(Paths, OutOfAPlaceThatFitsExactly) {
    PathGrid grid{{-10, -10}, {20, 20}, 1.0F};
    for (int x = -2; x < 2; ++x) {
        grid.block({x, -2});
        grid.block({x, 1});
    }
    std::vector<vec2f> way;
    const vec2f from{0.0F, 0.0F};
    ASSERT_TRUE(grid.isFree(from, from, 1.0F));
    EXPECT_TRUE(grid.find(from, {0, 5}, 1.0F, way));
    PathFlow flow;
    grid.flowTo({0, 5}, 1.0F, flow);
    const auto next = grid.next(flow, from);
    ASSERT_TRUE(next.has_value());
    EXPECT_GT(std::abs(next->x), 2.0F);
}

TEST(Paths, OneAndManyAgreeFromEverywhere) {
    RNG rng{9};
    u32 ways = 0;
    u32 refused = 0;
    std::vector<vec2f> way;
    for (int round = 0; round < 400; ++round) {
        PathGrid grid{{-6, -6}, {12, 12}, 0.5F};
        for (u32 i = 0; i < 144; ++i) {
            grid.block(grid.cellOf(i), rng.rngf() < 0.25F);
        }
        const vec2f to = grid.middleOf(as<u32>(rng.rngf(0.0F, 143.9F)));
        const f32 radius = rng.rngf(0.05F, 0.7F);
        PathFlow flow;
        grid.flowTo(to, radius, flow);
        for (int i = 0; i < 20; ++i) {
            const vec2f from{rng.rngf(-3.0F, 3.0F), rng.rngf(-3.0F, 3.0F)};
            if (grid.isFree(from, to, radius)) {
                continue;
            }
            const bool is_found = grid.find(from, to, radius, way);
            ASSERT_EQ(grid.next(flow, from).has_value(), is_found) << round;
            ASSERT_EQ(grid.endOf(flow, from).has_value(), is_found) << round;
            ++(is_found ? ways : refused);
            if (is_found && grid.isFree(from, from, radius)) {
                // On the first bit, to the middle of a cell, a corner may be closer by half a cell.
                const f32 room = radius - 0.26F;
                ASSERT_TRUE(grid.isFree(from, way.front(), room)) << round;
                ASSERT_TRUE(grid.isFree(from, *grid.next(flow, from), room)) << round;
            }
        }
    }
    EXPECT_GT(ways, 500);
    EXPECT_GT(refused, 500);
}

TEST(Paths, AFlowBelongsToItsGrid) {
    PathGrid one = wall(1);
    PathGrid other{{-10, -10}, {20, 20}, 1.0F};
    for (int y = -10; y < 10; ++y) {
        other.block({0, y}, y != -8);
    }
    PathFlow flow;
    const auto up = [&](PathGrid& grid) {
        grid.flowTo({5, 0}, 0.4F, flow);
        return grid.next(flow, {-5, 0}).value().y > 0.0F;
    };
    EXPECT_TRUE(up(one));
    EXPECT_FALSE(up(other));
    PathGrid copy = one;
    EXPECT_TRUE(up(copy));
    one.block({0, 5});
    one.block({0, -8}, false);
    copy.block({9, 9});
    copy.block({9, 8});
    EXPECT_FALSE(up(one));
    EXPECT_TRUE(up(copy));
    copy = PathGrid{{-10, -10}, {20, 20}, 1.0F};
    copy.flowTo({1, 0}, 0.4F, flow);
    EXPECT_EQ(copy.next(flow, {-5, 0}), vec2f(1, 0));
}

TEST(Paths, NobodyIsAsLargeAsAWorld) {
    PathGrid grid = wall(3);
    std::vector<vec2f> way;
    for (const f32 radius : {1e6F, 1e9F, 1e30F}) {
        EXPECT_FALSE(grid.isFree({-5, 0}, {-4, 0}, radius));
        EXPECT_FALSE(grid.find({-5, 0}, {5, 0}, radius, way));
        PathFlow flow;
        grid.flowTo({5, 0}, radius, flow);
        EXPECT_FALSE(grid.next(flow, {-5, 0}).has_value());
    }
}

TEST(Paths, ItGivesUpInTime) {
    PathGrid grid = wall(0);
    std::vector<vec2f> way;
    EXPECT_FALSE(grid.find({-5, 0}, {5, 0}, 0.4F, way));
    grid.block({0, 9}, false);
    EXPECT_FALSE(grid.find({-5, 0}, {5, 0}, 0.4F, way, 20));
    EXPECT_LE(std::ranges::count_if(grid.visits_, [&](const auto& visit) { return visit.search == grid.search_ && visit.is_done; }), 20);
    EXPECT_TRUE(grid.find({-5, 0}, {5, 0}, 0.4F, way));
}

// Everybody comes from everywhere, in steps of any size, and nobody touches the wall.
TEST(Paths, ManyWithOneFlow) {
    PathGrid grid = wall(3);
    PathFlow flow;
    EXPECT_FALSE(grid.next(flow, {0, 0}).has_value()) << "Nobody has asked for it yet.";
    RNG rng{2};
    const vec2f to{6.3F, -4.2F};
    grid.flowTo(to, 0.6F, flow);
    for (int i = 0; i < 100; ++i) {
        const vec2f from{rng.rngf(-9.3F, -0.7F), rng.rngf(-9.3F, 9.3F)};
        vec2f pos = from;
        f32 way = 0.0F;
        for (int step = 0; step < 2000 && pos != to; ++step) {
            const auto next = grid.next(flow, pos);
            ASSERT_TRUE(next.has_value());
            const f32 rest = glm::distance(pos, *next);
            const f32 most = rng.rngf(0.02F, 0.3F);
            const vec2f there = rest <= most ? *next : pos + ((*next - pos) * (most / rest));
            way += glm::distance(pos, there);
            pos = there;
            ASSERT_GE(roomAt(grid, {-10, -10}, {20, 20}, 1.0F, pos), 0.59F);
        }
        ASSERT_EQ(pos, to) << from.x << " " << from.y;
        const vec2f hole{0.5F, 6.5F};
        EXPECT_LT(way, (glm::distance(from, hole) + glm::distance(hole, to)) * 1.1F + 0.5F);
    }

    // The same cell needs no work, but the place is another one.
    const auto* const memory = flow.costs_.data();
    flow.costs_[0] = 77;
    grid.flowTo(to + 0.1F, 0.6F, flow);
    EXPECT_EQ(flow.costs_[0], 77);
    EXPECT_EQ(grid.next(flow, {6.1F, -4.4F}), to + 0.1F);
    grid.block({-9, 0});
    grid.flowTo(to, 0.6F, flow);
    EXPECT_NE(flow.costs_[0], 77);
    EXPECT_EQ(flow.costs_.data(), memory);
}
