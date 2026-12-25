#include <algorithm>
#include <bit>
#include <map>
#include <thread>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/game/SpatialGrid.h"
#include "mle/utils/RNG.h"

namespace {
using Thing = SpatialGrid::Thing;
constexpr u32 ALL = ~0U;

/// Changes when one of many values does, or their order.
struct Checksum {
    u64 value = 0xcbf29ce484222325ULL;

    void add(u64 v) { value = (value ^ v) * 0x100000001b3ULL; }
};

std::vector<u64> sorted(std::vector<u64> ids) {
    std::ranges::sort(ids);
    return ids;
}

/// What a search tells, in its order. `search` gets a function for the things.
std::vector<u64> idsOf(const auto& search) {
    std::vector<u64> ret;
    search([&](const Thing& thing) { ret.push_back(thing.id); });
    return ret;
}

/// How many cells and things a search looks at
u64 workOf(const auto& search) {
    const u64 before = SpatialGrid::answers().looked_at;
    search();
    return SpatialGrid::answers().looked_at - before;
}

/// Asks a grid, and compares its answers with those of the simplest code that is right.
struct Comparison {
    SpatialGrid grid;
    std::map<u64, Thing> things{};  // The same as in the grid
    Checksum checksum;

    [[nodiscard]] std::vector<const Thing*> with(u32 layers) const {
        std::vector<const Thing*> ret;
        for (const auto& [_, thing] : things) {
            if ((thing.layers & layers) != 0) {
                ret.push_back(&thing);
            }
        }
        return ret;
    }

    void expectSame(const std::vector<u64>& ids, u32 layers, const auto& touches) {
        std::vector<u64> expected;
        for (const Thing* thing : with(layers)) {
            if (touches(vec2d{thing->pos}, as<f64>(thing->radius))) {
                expected.push_back(thing->id);
            }
        }
        EXPECT_EQ(sorted(ids), expected);
        std::ranges::for_each(ids, [&](u64 id) { checksum.add(id); });
    }

    void overlap(vec2f center, f32 radius, u32 layers) {
        expectSame(idsOf([&](const auto& fn) { grid.overlap({center, radius}, layers, fn); }), layers,
                   [&](vec2d pos, f64 r) { return glm::distance2(pos, vec2d{center}) <= (r + radius) * (r + radius); });
    }

    void inRect(const Rectf& area, u32 layers) {
        expectSame(idsOf([&](const auto& fn) { grid.inRect(area, layers, fn); }), layers, [&](vec2d pos, f64 r) {
            const vec2d outside = glm::max(glm::max(vec2d{area.min()} - pos, pos - vec2d{area.max()}), 0.0);
            return glm::length2(outside) <= r * r;
        });
    }

    void along(vec2f from, vec2f to, f32 radius, u32 layers) {
        std::map<u64, f32> met;
        f32 last = 0.0F;
        grid.along(from, to, radius, layers, [&](const Thing& thing, f32 distance) {
            EXPECT_GE(distance, last) << "the nearest one first";
            last = distance;
            met[thing.id] = distance;
            checksum.add(thing.id);
            checksum.add(std::bit_cast<u32>(distance));
        });
        const vec2d way = vec2d{to} - vec2d{from};
        for (const Thing* thing : with(layers)) {
            // They touch where |from + way * t - pos| = reach.
            const vec2d pos = vec2d{from} - vec2d{thing->pos};
            const f64 reach = as<f64>(radius) + thing->radius;
            const f64 a = glm::dot(way, way);
            const f64 b = glm::dot(pos, way);
            const f64 c = glm::dot(pos, pos) - (reach * reach);
            const f64 t = (-b - std::sqrt((b * b) - (a * c))) / a;  // NaN when they never do
            const bool is_met = met.contains(thing->id);
            const f32 distance = is_met ? met.at(thing->id) : 0.0F;
            met.erase(thing->id);
            if (c <= 0.0) {
                EXPECT_TRUE(is_met && distance == 0.0F) << thing->id << " touches it from the start";
            } else if (is_met && t >= 0.0 && t <= 1.0) {
                EXPECT_NEAR(distance, t * std::sqrt(a), 1e-2F + (1e-6F * radius)) << thing->id;
            } else if (is_met || (t >= 0.0 && t <= 1.0)) {
                // Only when they hardly touch, or right at the end, two ways to calculate it may not agree.
                const f64 closest = a == 0.0 ? 0.0 : std::clamp(-b / a, 0.0, 1.0);
                EXPECT_NEAR(glm::length(pos + (way * closest)), reach, 1e-9 * (1.0 + reach)) << thing->id;
            }
        }
        EXPECT_TRUE(met.empty());
    }

    void nearest(vec2f pos, f32 range, u32 layers) const {
        const auto accept = [](const Thing& thing) { return thing.id % 3 != 0; };
        const auto distance = [&](const Thing& thing) { return as<f32>(glm::distance(vec2d{thing.pos}, vec2d{pos}) - thing.radius); };
        const Thing* expected = nullptr;
        for (const Thing* thing : with(layers)) {
            if (accept(*thing) && distance(*thing) <= range && (expected == nullptr || distance(*thing) < distance(*expected))) {
                expected = thing;
            }
        }
        const auto found = grid.nearest(pos, range, layers, accept);
        ASSERT_EQ(found.has_value(), expected != nullptr);
        EXPECT_TRUE(!found || found->id == expected->id) << distance(found.value_or(Thing{})) << " and " << distance(*expected);
    }
};

struct World {
    const char* name;
    f32 cell;
    vec2f center;
    f32 half;      // The things are up to this far away from the center.
    f32 far_away;  // Some are much farther away, and as large as that.
    f32 step;      // All numbers are multiples of this, so many things touch exactly.
};
}  // namespace

TEST(SpatialGrid, FindsWhatASlowSearchFinds) {
    Checksum checksum;
    for (const World& world : {World{"a game", 2.0F, {}, 12.0F, 40.0F, 0.0F}, World{"touching", 1.0F, {}, 5.0F, 8.0F, 0.25F},
                               World{"far from 0", 2.0F, {10'000.0F, -10'000.0F}, 12.0F, 1e30F, 0.0F}, World{"small cells", 0.02F, {}, 3.0F, 1e9F, 0.0F},
                               World{"one cell", 1000.0F, {}, 12.0F, 2000.0F, 0.5F}}) {
        SCOPED_TRACE(world.name);
        RNG rng{7};
        Comparison both{.grid = SpatialGrid{world.cell}, .checksum = checksum};
        const auto number = [&](f32 min, f32 max) {
            const f32 v = rng.rngf(min, max);
            return world.step > 0.0F ? std::round(v / world.step) * world.step : v;
        };
        const auto place = [&] {
            const f32 half = rng.maybe(0.02F) ? world.far_away : world.half;
            return world.center + vec2f{number(-half, half), number(-half, half)};
        };
        const auto size = [&] { return rng.maybe(0.02F) ? number(0.0F, world.far_away) : rng.maybe(0.1F) ? 0.0F : number(0.2F, 0.7F); };
        for (int i = 0; i < 2'000 && !HasFailure(); ++i) {
            const u64 id = rng.rngu(0, 200) * 0x1'0000'0001ULL;
            if (rng.maybe(0.2F)) {
                both.grid.remove(id);
                both.things.erase(id);
            } else {
                both.things[id] = {.id = id, .pos = place(), .radius = size(), .layers = as<u32>(rng.rngu(0, 7))};
                both.grid.set(both.things[id]);
            }
            ASSERT_EQ(both.grid.size(), both.things.size());

            const u32 layers = as<u32>(rng.rngu(1, 7));
            const vec2f pos = place();
            const f32 radius = 3.0F * size();
            both.overlap(pos, radius, layers);
            both.inRect({pos, vec2f{number(-9.0F, 9.0F), number(0.0F, 4.0F)}}, layers);
            both.along(pos, rng.maybe(0.1F) ? pos : pos + vec2f{number(-12.0F, 12.0F), number(-12.0F, 12.0F)}, radius, layers);
            both.nearest(pos, rng.maybe(0.1F) ? inf<f32>() : number(0.0F, 12.0F), layers);
        }
        checksum = both.checksum;
    }
    // The same answers in the same order with every compiler, or a recorded game does not play the same again.
    EXPECT_EQ(checksum.value, 15606684978911822022U);
}

TEST(SpatialGrid, TellsAFewThingsOnlyOnce) {
    // With fewer things than cells it does not look at the cells.
    RNG rng{1};
    SpatialGrid grid{1.0F};
    for (int i = 0; i < 2'000; ++i) {
        grid.set({.id = rng.rngu(0, 6), .pos = {rng.rngf(-2.0F, 2.0F), rng.rngf(-2.0F, 2.0F)}, .radius = rng.rngf(0.0F, 2.0F)});
        const Circle area{{rng.rngf(-2.0F, 2.0F), rng.rngf(-2.0F, 2.0F)}, rng.rngf(0.0F, 1.0F)};
        const auto ids = sorted(idsOf([&](const auto& fn) { grid.overlap(area, ALL, fn); }));
        EXPECT_TRUE(std::ranges::adjacent_find(ids) == ids.end()) << "search " << i;
    }
}

TEST(SpatialGrid, AClearedGridIsLikeANewOne) {
    const auto play = [](SpatialGrid& grid) {
        RNG rng{1};
        std::vector<u64> ret;
        for (u64 i = 0; i < 2'000; ++i) {
            grid.set({.id = rng.rngu(0, i / 10), .pos = {rng.rngf(-4.0F, 4.0F), rng.rngf(-4.0F, 4.0F)}, .radius = 0.4F});
            grid.overlap({{0.0F, 0.0F}, 2.0F}, ALL, [&](const Thing& thing) { ret.push_back(thing.id); });
        }
        return ret;
    };
    SpatialGrid grid;
    const auto first = play(grid);
    grid.clear();
    EXPECT_EQ(play(grid), first) << "In the same order too";
}

TEST(SpatialGrid, ALargeThingDoesNotSlowDownSmallSearches) {
    RNG rng{1};
    const auto place = [&] { return vec2f{rng.rngf(-40.0F, 40.0F), rng.rngf(-40.0F, 40.0F)}; };
    std::vector<vec2f> places(200);
    std::ranges::generate(places, place);
    SpatialGrid grid;
    const auto work = [&] {
        return workOf([&] {
            for (const vec2f pos : places) {
                grid.overlap({pos, 0.5F}, ALL, [](const Thing& /*thing*/) {});
                grid.along(pos, pos + vec2f{3.0F, 3.0F}, 0.1F, ALL, [](const Thing& /*thing*/, f32 /*distance*/) {});
                std::ignore = grid.nearest(pos, 1.0F, ALL);
            }
        });
    };
    grid.set({.id = 5'000, .pos = {1.0F, 2.0F}, .radius = 30.0F});
    grid.set({.id = 5'001, .pos = {1e30F, 2.0F}, .radius = 1.0F});
    grid.set({.id = 5'002, .pos = {0.0F, 0.0F}, .radius = 1e30F});
    for (u64 i = 0; i < 3'000; ++i) {
        grid.set({.id = i, .pos = place(), .radius = 0.4F});
    }
    const u64 with_large_ones = work();
    for (u64 id = 5'000; id < 5'003; ++id) {
        grid.remove(id);
    }
    const u64 without = work();
    EXPECT_LT(without, places.size() * 100) << "of 3,000 things";
    EXPECT_GT(with_large_ones, without);
    EXPECT_LT(with_large_ones, without + (places.size() * 30));

    const SpatialGrid used = grid;
    grid = SpatialGrid{};
    for (u64 i = 0; i < 3'000; ++i) {
        grid.set(*used.find(i));
    }
    EXPECT_EQ(work(), without) << "Nothing is left of the large ones.";
}

TEST(SpatialGrid, ALongBeamOnlyLooksAtCellsNextToIt) {
    SpatialGrid grid{1.0F};
    for (u64 i = 0; i < 90'000; ++i) {
        grid.set({.id = i, .pos = vec2f{i % 300, i / 300} + 0.5F, .radius = 0.3F});
    }
    usize hits = 0;
    EXPECT_LT(workOf([&] { grid.along({10.0F, 10.0F}, {210.0F, 210.0F}, 0.1F, ALL, [&](const Thing& /*thing*/, f32 /*distance*/) { ++hits; }); }), 4'000U);
    EXPECT_GE(hits, 200U);
}

TEST(SpatialGrid, FnMayChangeTheGridAndSearchAgain) {
    SpatialGrid grid;
    const auto fill = [&] {
        for (u64 i = 0; i < 200; ++i) {
            grid.set({.id = i, .pos = {as<f32>(i) * 0.1F, 0.0F}, .radius = 0.5F});
        }
    };
    // Each explosion removes who is there and starts the next one.
    fill();
    std::vector<u64> order;
    const auto explode = [&](const auto& self, vec2f pos) -> void {
        grid.overlap({pos, 1.0F}, ALL, [&](const Thing& thing) {
            grid.remove(thing.id);
            order.push_back(thing.id);
            self(self, thing.pos);
        });
    };
    explode(explode, {0.0F, 0.0F});
    EXPECT_EQ(grid.size(), 0U);
    EXPECT_EQ(order.size(), 200U) << "What is gone does not come again.";

    // Things that come while a search tells its answers belong to the next one.
    fill();
    usize count = 0;
    grid.inRect({-10.0F, -10.0F, 100.0F, 100.0F}, ALL, [&](const Thing& thing) {
        ++count;
        grid.set({.id = thing.id + 1'000, .pos = thing.pos, .radius = 0.5F});
    });
    EXPECT_EQ(count, 200U);
    EXPECT_EQ(grid.size(), 400U);
    EXPECT_TRUE(SpatialGrid::answers().list.empty());
}

TEST(SpatialGrid, WhatComesBackWithTheSameIdBelongsToTheNextSearch) {
    SpatialGrid grid;
    grid.set({.id = 1, .radius = 0.5F});
    grid.set({.id = 2, .radius = 0.5F});
    usize count = 0;
    grid.overlap({vec2f{0.0F}, 1.0F}, ALL, [&](const Thing& thing) {
        ++count;
        const u64 other = 3 - thing.id;
        grid.remove(other);
        grid.set({.id = other, .pos = {100.0F, 0.0F}, .radius = 0.5F});
    });
    EXPECT_EQ(count, 1U);
}

TEST(SpatialGrid, FindsIdsThatDifferOnlyAtTheTop) {
    SpatialGrid grid;
    for (u64 i = 0; i < 1'000; ++i) {
        grid.set({.id = i << 48U, .radius = 0.5F});
    }
    const auto used = std::ranges::count_if(grid.by_id_, [](u32 first) { return first != SpatialGrid::NONE; });
    EXPECT_GT(used, 300) << "Otherwise it has to go through long lists.";
}

TEST(SpatialGrid, FalseEndsASearch) {
    SpatialGrid grid;
    for (u64 i = 0; i < 9; ++i) {
        grid.set({.id = i, .pos = {as<f32>(i), 0.0F}, .radius = 0.25F});
    }
    // An arrow that goes through three
    std::vector<u64> hit;
    grid.along({9.0F, 0.0F}, {-9.0F, 0.0F}, 0.25F, ALL, [&](const Thing& thing, f32 distance) {
        hit.push_back(thing.id);
        EXPECT_EQ(distance, 9.0F - as<f32>(thing.id) - 0.5F) << "Where the edges touch";
        return hit.size() < 3;
    });
    EXPECT_EQ(hit, (std::vector<u64>{8, 7, 6}));
    int count = 0;
    grid.overlap({{0.0F, 0.0F}, 20.0F}, ALL, [&](const Thing& /*thing*/) { return ++count < 2; });
    grid.inRect({-20.0F, -20.0F, 40.0F, 40.0F}, ALL, [&](const Thing& /*thing*/) { return ++count < 4; });
    EXPECT_EQ(count, 4);
}

TEST(SpatialGrid, NearestAsksForEachThingOnce) {
    SpatialGrid grid;
    for (u64 i = 0; i < 300; ++i) {
        grid.set({.id = i, .pos = {as<f32>(i % 20), as<f32>(i / 20)}, .radius = 0.4F});
    }
    usize asked = 0;
    f32 last = 0.0F;
    const vec2f pos{3.3F, 5.1F};
    EXPECT_FALSE(grid.nearest(pos, inf<f32>(), ALL, [&](const Thing& thing) {
        ++asked;
        EXPECT_GE(glm::distance(thing.pos, pos), last - 1e-5F) << "the nearest ones first";
        last = glm::distance(thing.pos, pos);
        return false;
    }));
    EXPECT_EQ(asked, 300U);
}

TEST(SpatialGrid, NeedsNoMemoryWhileThingsMove) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count";
    }
    RNG rng{3};
    SpatialGrid grid;
    std::vector<vec2f> places(10'000);
    const auto step = [&] {
        for (u64 i = 0; i < places.size(); ++i) {
            places[i] += vec2f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F)};
            if (i % 10 == 0) {
                grid.remove(i);
            }
            grid.set({.id = i, .pos = places[i], .radius = 0.4F});
        }
        grid.overlap({{0.0F, 0.0F}, 1e6F}, ALL, [](const Thing& /*thing*/) {});
        std::ignore = grid.nearest({0.0F, 0.0F}, inf<f32>(), 2);
    };
    step();
    const u32 before = threadAllocations();
    step();
    step();
    grid.clear();
    step();
    EXPECT_EQ(threadAllocations(), before);
}

TEST(SpatialGrid, NumbersThatMakeNoSenseChangeNothing) {
    SpatialGrid grid;
    grid.set({.id = 1, .pos = {1.0F, 2.0F}, .radius = 0.5F});
    const vec2f nowhere{nan<f32>(), 0.0F};
    const vec2f endless{0.0F, -inf<f32>()};
    const auto count = [&](const auto& search) { return idsOf(search).size(); };
    for (const u64 id : {1, 2}) {
        grid.set({.id = id, .pos = nowhere});
        grid.set({.id = id, .pos = endless});
        for (const f32 radius : {-1.0F, nan<f32>(), inf<f32>()}) {
            grid.set({.id = id, .pos = {5.0F, 5.0F}, .radius = radius});
        }
    }
    EXPECT_EQ(grid.size(), 1U);
    ASSERT_NE(grid.find(1), nullptr);
    EXPECT_EQ(grid.find(1)->pos, (vec2f{1.0F, 2.0F}));
    grid.remove(2);

    for (const vec2f pos : {nowhere, endless}) {
        EXPECT_EQ(count([&](const auto& fn) { grid.overlap({pos, 1e9F}, ALL, fn); }), 0U);
        EXPECT_EQ(count([&](const auto& fn) { grid.inRect({pos, {1e9F, 1e9F}}, ALL, fn); }), 0U);
        grid.along(pos, {0.0F, 0.0F}, 1e9F, ALL, [](const Thing& /*thing*/, f32 /*distance*/) { ADD_FAILURE(); });
        grid.along({0.0F, 0.0F}, pos, 1e9F, ALL, [](const Thing& /*thing*/, f32 /*distance*/) { ADD_FAILURE(); });
        EXPECT_FALSE(grid.nearest(pos, 1e9F, ALL));
    }
    for (const f32 radius : {-1.0F, nan<f32>()}) {
        EXPECT_EQ(count([&](const auto& fn) { grid.overlap({{1.0F, 2.0F}, radius}, ALL, fn); }), 0U);
        EXPECT_FALSE(grid.nearest({1.0F, 2.0F}, radius, ALL));
    }
    // Endless is fine for a search, and so is the largest number.
    for (const f32 radius : {max<f32>(), inf<f32>()}) {
        EXPECT_EQ(count([&](const auto& fn) { grid.overlap({{-1e38F, 0.0F}, radius}, ALL, fn); }), 1U);
        EXPECT_TRUE(grid.nearest({-1e38F, 0.0F}, radius, ALL));
    }
}

TEST(SpatialGrid, SeveralThreadsMaySearch) {
    RNG rng{4};
    SpatialGrid grid;
    for (u64 i = 0; i < 500; ++i) {
        grid.set({.id = i, .pos = {rng.rngf(-9.0F, 9.0F), rng.rngf(-9.0F, 9.0F)}, .radius = 0.4F});
    }
    const auto search = [&grid] {
        std::vector<u64> ret;
        for (int i = 0; i < 50; ++i) {
            const vec2f pos{as<f32>(i % 10), as<f32>(i / 10)};
            grid.overlap({pos, 1.0F}, ALL, [&](const Thing& thing) {
                ret.push_back(thing.id);
                ret.push_back(grid.nearest(thing.pos, 2.0F, ALL, [&](const Thing& other) { return other.id != thing.id; }).value_or(Thing{}).id);
            });
        }
        return ret;
    };
    std::vector<std::vector<u64>> results(4);
    {
        std::vector<std::jthread> threads;
        threads.reserve(results.size());
        for (auto& result : results) {
            threads.emplace_back([&] { result = search(); });
        }
    }
    for (const auto& result : results) {
        EXPECT_EQ(result, search());
    }
}
