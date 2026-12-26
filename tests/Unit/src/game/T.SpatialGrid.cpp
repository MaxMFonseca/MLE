#include <algorithm>
#include <cmath>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/game/SpatialGrid.h"
#include "mle/utils/RNG.h"

namespace {
/// How many cells and circles a search looks at
u64 workOf(SpatialGrid& grid, const auto& search) {
    const u64 before = grid.looked_at_;
    search();
    return grid.looked_at_ - before;
}

struct World {
    const char* name;
    f32 cell;
    vec2f center;
    f32 half;      // The circles are up to this far away from the center.
    f32 far_away;  // Some are much farther away, and as large as that.
    f32 step;      // All numbers are multiples of this, so many circles touch exactly.
};
}  // namespace

TEST(SpatialGrid, FindsWhatASlowSearchFinds) {
    SpatialGrid grid;
    for (const World& world : {World{"a game", 2.0F, {}, 12.0F, 40.0F, 0.0F}, World{"touching", 1.0F, {}, 5.0F, 8.0F, 0.25F},
                               World{"far from 0", 2.0F, {10'000.0F, -10'000.0F}, 12.0F, 1e30F, 0.0F}, World{"small cells", 0.02F, {}, 3.0F, 1e9F, 0.0F},
                               World{"one cell", 1000.0F, {}, 12.0F, 2000.0F, 0.5F}}) {
        SCOPED_TRACE(world.name);
        RNG rng{7};
        const auto number = [&](f32 min, f32 max) {
            const f32 v = rng.rngf(min, max);
            return world.step > 0.0F ? std::round(v / world.step) * world.step : v;
        };
        const auto place = [&] {
            const f32 half = rng.maybe(0.02F) ? world.far_away : world.half;
            return world.center + vec2f{number(-half, half), number(-half, half)};
        };
        const auto size = [&] { return rng.maybe(0.02F) ? number(0.0F, world.far_away) : rng.maybe(0.1F) ? 0.0F : number(0.2F, 0.7F); };
        std::vector<Circle> circles;
        for (int i = 0; i < 2'000 && !HasFailure(); ++i) {
            if (i % 500 == 0) {
                grid.clear(world.cell);
                circles.clear();
            }
            circles.emplace_back(place(), size());
            grid.add(circles.back().center(), circles.back().radius());

            const vec2f from = place();
            const vec2f to = from + (rng.maybe(0.3F) ? vec2f{0.0F} : vec2f{number(-12.0F, 12.0F), number(-12.0F, 12.0F)});
            const f32 radius = 3.0F * size();
            const auto found = from == to ? grid.at({from, radius}) : grid.along(from, to, radius);
            std::vector<bool> is_found(circles.size());
            for (const u32 n : found) {
                ASSERT_LT(n, circles.size());
                EXPECT_FALSE(is_found[n]) << "Each only once";
                is_found[n] = true;
            }
            for (usize n = 0; n < circles.size(); ++n) {
                // The point of the way that is closest to the circle
                const vec2d way = vec2d{to} - vec2d{from};
                const vec2d pos = vec2d{circles[n].center()} - vec2d{from};
                const f64 t = from == to ? 0.0 : std::clamp(glm::dot(pos, way) / glm::dot(way, way), 0.0, 1.0);
                const f64 distance = glm::distance(pos, way * t);
                const f64 reach = as<f64>(radius) + circles[n].radius();
                if (is_found[n] != (distance <= reach)) {
                    EXPECT_NEAR(distance, reach, 1e-9 * (1.0 + reach)) << "Only when they hardly touch, two ways to calculate it may not agree.";
                }
            }
        }
    }
}

TEST(SpatialGrid, ALargeCircleDoesNotSlowDownSmallSearches) {
    RNG rng{1};
    const auto place = [&] { return vec2f{rng.rngf(-40.0F, 40.0F), rng.rngf(-40.0F, 40.0F)}; };
    std::vector<vec2f> places(3'200);
    std::ranges::generate(places, place);
    const std::span searches = std::span{places}.first(200);
    SpatialGrid grid;
    const auto work = [&](const std::vector<Circle>& large) {
        grid.clear(2.0F);
        std::ranges::for_each(large, [&](const Circle& c) { grid.add(c.center(), c.radius()); });
        std::ranges::for_each(places | std::views::drop(200), [&](vec2f pos) { grid.add(pos, 0.4F); });
        return workOf(grid, [&] {
            for (const vec2f pos : searches) {
                std::ignore = grid.at({pos, 0.5F});
                std::ignore = grid.along(pos, pos + vec2f{3.0F, 3.0F}, 0.1F);
            }
        });
    };
    const u64 without = work({});
    const u64 with_large_ones = work({{{1.0F, 2.0F}, 30.0F}, {{1e30F, 2.0F}, 1.0F}, {{0.0F, 0.0F}, 1e30F}});
    EXPECT_LT(without, searches.size() * 70) << "of 3,000 circles";
    EXPECT_GT(with_large_ones, without);
    EXPECT_LT(with_large_ones, without + (searches.size() * 20));
}

TEST(SpatialGrid, ALongBeamOnlyLooksAtCellsNextToIt) {
    SpatialGrid grid;
    grid.clear(1.0F);
    for (u32 i = 0; i < 90'000; ++i) {
        grid.add(vec2f{i % 300, i / 300} + 0.5F, 0.3F);
    }
    usize hits = 0;
    EXPECT_LT(workOf(grid, [&] { hits = grid.along({10.0F, 10.0F}, {210.0F, 210.0F}, 0.1F).size(); }), 4'000U);
    EXPECT_GE(hits, 200U);
}

TEST(SpatialGrid, EveryStepIsLikeTheFirstOneAndNeedsNoMemory) {
    SpatialGrid grid;
    std::vector<u32> answers;
    const auto step = [&] {
        RNG rng{3};
        grid.clear(2.0F);
        answers.clear();
        for (int i = 0; i < 10'000; ++i) {
            grid.add({rng.rngf(-50.0F, 50.0F), rng.rngf(-50.0F, 50.0F)}, 0.4F);
            answers.append_range(grid.at({{0.0F, 0.0F}, i % 1'000 == 0 ? 1e6F : 1.0F}));
        }
    };
    step();
    const auto first = answers;
    const u32 before = threadAllocations();
    step();
    EXPECT_EQ(threadAllocations(), before);
    EXPECT_EQ(answers, first) << "In the same order too";
}
