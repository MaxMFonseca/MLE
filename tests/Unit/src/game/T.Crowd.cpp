#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/game/Crowd.h"
#include "mle/utils/RNG.h"

namespace {
constexpr f32 IMMOVABLE = inf<f32>();

/// The largest part of their radii by which two bodies overlap
f32 deepestOverlap(const std::vector<CircleBody>& bodies) {
    f32 ret = 0.0F;
    for (usize a = 0; a < bodies.size(); ++a) {
        for (usize b = 0; b < a; ++b) {
            const f32 reach = bodies[a].radius + bodies[b].radius;
            ret = std::max(ret, 1.0F - (glm::distance(bodies[a].pos, bodies[b].pos) / reach));
        }
    }
    return ret;
}

f32 farthestStep(const std::vector<CircleBody>& before, const std::vector<CircleBody>& after) {
    f32 ret = 0.0F;
    for (usize i = 0; i < before.size(); ++i) {
        ret = std::max(ret, glm::distance(before[i].pos, after[i].pos));
    }
    return ret;
}

std::vector<CircleBody> crowdAround(vec2f center, u64 count, f32 half, RNG& rng) {
    std::vector<CircleBody> ret(count);
    for (u64 i = 0; i < count; ++i) {
        ret[i] = {.id = i, .pos = center + vec2f{rng.rngf(-half, half), rng.rngf(-half, half)}, .radius = 0.4F};
    }
    return ret;
}

/// Everybody walks to a point with 3 units per second.
void walkTo(std::vector<CircleBody>& bodies, vec2f target) {
    for (CircleBody& b : bodies) {
        const vec2f way = target - b.pos;
        const f32 distance = glm::length(way);
        b.move = distance > 0.05F ? way * (0.05F / distance) : way;
    }
}

/// Walls between corners
std::vector<Wall> roomOf(const std::vector<vec2f>& corners) {
    std::vector<Wall> ret(corners.size());
    for (usize i = 0; i < corners.size(); ++i) {
        ret[i] = {.from = corners[i], .to = corners[(i + 1) % corners.size()]};
    }
    return ret;
}

bool isInside(const std::vector<vec2f>& corners, vec2d p) {
    bool ret = false;
    for (usize i = 0; i < corners.size(); ++i) {
        const vec2d a{corners[i]};
        const vec2d b{corners[(i + 1) % corners.size()]};
        if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + ((b.x - a.x) * (p.y - a.y) / (b.y - a.y))) {
            ret = !ret;
        }
    }
    return ret;
}

/// The corners of a room around a point
std::vector<vec2f> anyRoom(vec2f center, vec2f size, RNG& rng) {
    std::vector<vec2f> ret(rng.rngu(4, 9));
    for (usize i = 0; i < ret.size(); ++i) {
        const f32 angle = 2.0F * std::numbers::pi_v<f32> * (as<f32>(i) + rng.rngf(-0.3F, 0.3F)) / as<f32>(ret.size());
        ret[i] = center + (vec2f{std::cos(angle), std::sin(angle)} * rng.rngf(size.x, size.y));
    }
    return ret;
}

/// How much closer to a wall than its radius a body is
f32 depthIn(const Wall& wall, const CircleBody& b) {
    const vec2f way = wall.to - wall.from;
    const f32 t = std::clamp(glm::dot(b.pos - wall.from, way) / glm::length2(way), 0.0F, 1.0F);
    return b.radius - glm::distance(b.pos, wall.from + (way * t));
}
}  // namespace

TEST(Crowd, ComesApartFromOnePointAndRests) {
    RNG rng{1};
    for (const auto& [start, count] : {std::pair{vec2f{0.0F, 0.0F}, 500U}, {vec2f{10'000.0F, -10'000.0F}, 100U}}) {
        auto bodies = crowdAround(start, count, 0.0F, rng);
        for (int step = 0; step < 3 * 60; ++step) {
            separate(bodies);
        }
        EXPECT_LT(deepestOverlap(bodies), 0.012F);
        vec2d middle{0.0};
        for (const CircleBody& b : bodies) {
            middle += (vec2d{b.pos} - vec2d{start}) / as<f64>(count);
        }
        EXPECT_LT(glm::length(middle), 0.05) << "They push each other, so all together they stay where they are.";
        for (const CircleBody& b : bodies) {
            EXPECT_LT(glm::distance(b.pos, start), 14.0F) << "Nobody is thrown out.";
        }
        for (int step = 0; step < 60; ++step) {
            separate(bodies);
        }
        const auto before = bodies;
        separate(bodies);
        EXPECT_EQ(farthestStep(before, bodies), 0.0F) << "It rests.";
    }
}

TEST(Crowd, AHeapThatWantsToOnePointIsNeitherPressedNorShakes) {
    RNG rng{3};
    auto bodies = crowdAround({}, 200, 12.0F, rng);
    // The one that they want to reach
    bodies.push_back({.id = 999, .radius = 0.5F, .weight = IMMOVABLE});
    for (int step = 0; step < 350; ++step) {
        walkTo(bodies, {});
        separate(bodies);
    }
    f32 moved = 0.0F;
    for (int step = 0; step < 60; ++step) {
        const auto before = bodies;
        walkTo(bodies, {});
        separate(bodies);
        EXPECT_LT(deepestOverlap(bodies), 0.05F);
        moved = std::max(moved, farthestStep(before, bodies));
    }
    EXPECT_LT(moved, 0.05F) << "Nobody is faster than he walks.";
    const auto before = bodies;
    for (int step = 0; step < 60; ++step) {
        walkTo(bodies, {});
        separate(bodies);
    }
    f32 sum = 0.0F;
    for (usize i = 0; i < bodies.size(); ++i) {
        sum += glm::distance(before[i].pos, bodies[i].pos);
    }
    EXPECT_LT(sum / 200.0F, 0.1F) << "In one second";
    EXPECT_EQ(bodies.back().pos, (vec2f{0.0F, 0.0F}));
}

TEST(Crowd, TheOrderOfTheListDoesNotMatter) {
    RNG rng{5};
    auto bodies = crowdAround({3.0F, 0.0F}, 150, 3.0F, rng);
    for (CircleBody& b : bodies) {
        b.id = rng.next();
        b.radius = rng.rngf(0.1F, 0.8F);
        b.weight = rng.maybe(0.05F) ? IMMOVABLE : rng.rngf(0.5F, 5.0F);
        b.layers = as<u32>(rng.rngu(1, 3));
        b.stops_at = as<u32>(rng.rngu(1, 3));
    }
    for (int i = 0; i < 20; ++i) {
        bodies[as<usize>(i)].pos = {3.0F, 0.0F};  // Where they go from there depends on their ids.
    }
    const auto walls = roomOf({{-1.0F, -4.0F}, {7.0F, -4.0F}, {8.0F, 5.0F}, {-2.0F, 4.0F}});
    auto shuffled = bodies;
    for (int step = 0; step < 60; ++step) {
        walkTo(bodies, {7.0F, 4.0F});
        separate(bodies, walls);
        rng.shuffle(std::span{shuffled});
        walkTo(shuffled, {7.0F, 4.0F});
        separate(shuffled, walls);
    }
    std::ranges::sort(bodies, {}, &CircleBody::id);
    std::ranges::sort(shuffled, {}, &CircleBody::id);
    u64 checksum = 0xcbf29ce484222325ULL;
    for (usize i = 0; i < bodies.size(); ++i) {
        ASSERT_EQ(bodies[i].id, shuffled[i].id);
        EXPECT_EQ(bodies[i].pos, shuffled[i].pos) << i;
        checksum = (checksum ^ std::bit_cast<u64>(std::array{bodies[i].pos.x, bodies[i].pos.y})) * 0x100000001b3ULL;
    }
    // Every compiler has to give this, or a recorded game does not play the same again.
    EXPECT_EQ(checksum, 8251063303419559265U);
}

TEST(Crowd, LightOnesMakeRoomForHeavyOnes) {
    // The way of each of the two when they overlap by 0.2
    const auto push = [](f32 weight_a, f32 weight_b) {
        std::vector<CircleBody> bodies{{.id = 1, .pos = {0.0F, 0.0F}, .weight = weight_a}, {.id = 2, .pos = {0.8F, 0.0F}, .weight = weight_b}};
        for (int i = 0; i < 10; ++i) {
            separate(bodies);
        }
        EXPECT_LT(deepestOverlap(bodies), 0.0101F);
        EXPECT_GT(deepestOverlap(bodies), -0.001F) << "Not farther than they have to";
        return vec2f{-bodies[0].pos.x, bodies[1].pos.x - 0.8F};
    };
    EXPECT_NEAR(push(1.0F, 1.0F).x, push(1.0F, 1.0F).y, 1e-5F);
    EXPECT_NEAR(push(3.0F, 1.0F).x * 3.0F, push(3.0F, 1.0F).y, 1e-5F);
    EXPECT_EQ(push(1.0F, IMMOVABLE).y, 0.0F);
    EXPECT_EQ(push(IMMOVABLE, 1.0F).x, 0.0F);

    // A boss walks through a crowd that cannot go through each other.
    RNG rng{6};
    auto bodies = crowdAround({}, 200, 5.0F, rng);
    for (int i = 0; i < 60; ++i) {
        separate(bodies);
    }
    bodies.push_back({.id = 1'000, .pos = {-10.0F, 0.0F}, .radius = 2.0F, .weight = 1'000.0F});
    for (int i = 0; i < 400; ++i) {
        bodies.back().move = {0.05F, 0.0F};
        separate(bodies);
    }
    EXPECT_GT(bodies.back().pos.x, 9.0F) << "Of 10, so nearly nothing holds it back.";
    EXPECT_LT(deepestOverlap(bodies), 0.1F);
}

TEST(Crowd, AGiantTouchesHundreds) {
    // It falls on a crowd, and then all want to where it stands.
    RNG rng{9};
    auto bodies = crowdAround({}, 300, 8.0F, rng);
    bodies.push_back({.id = 1'000, .radius = 12.0F, .weight = IMMOVABLE});
    for (int i = 0; i < 120; ++i) {
        walkTo(bodies, {});
        separate(bodies);
    }
    for (const CircleBody& b : std::span{bodies}.first(300)) {
        EXPECT_GT(glm::length(b.pos), 12.4F * 0.98F);
    }
}

TEST(Crowd, WhatCannotMoveStopsTheOthers) {
    // A pillar in the way, and one in a wall
    std::vector<CircleBody> bodies{{.id = 1, .pos = {0.0F, -0.01F}, .radius = 0.4F},
                                   {.id = 2, .pos = {3.0F, 0.0F}, .radius = 1.0F, .weight = IMMOVABLE},
                                   {.id = 3, .pos = {3.0F, 1.2F}, .radius = 0.5F, .weight = IMMOVABLE}};
    const std::vector<Wall> walls{{.from = {2.0F, 1.5F}, .to = {4.0F, 1.5F}}};
    f32 deepest = 0.0F;
    int steps = 0;
    for (; bodies[0].pos.x < 6.0F && steps < 600; ++steps) {
        bodies[0].move = glm::normalize(vec2f{7.0F, 0.0F} - bodies[0].pos) * 0.05F;
        separate(bodies, walls);
        deepest = std::max(deepest, 1.4F - glm::distance(bodies[0].pos, bodies[1].pos));
    }
    EXPECT_LT(steps, 600) << "It slides around it.";
    EXPECT_LT(deepest, 0.02F);
    EXPECT_EQ(bodies[1].pos, (vec2f{3.0F, 0.0F}));
    EXPECT_EQ(bodies[2].pos, (vec2f{3.0F, 1.2F}));
}

TEST(Crowd, ALongMoveEndsAtTheFirstOneInItsWay) {
    // Hundreds are closer to it, but not in its way.
    std::vector<CircleBody> bodies(400);
    for (u64 i = 0; i < 400; ++i) {
        bodies[i] = {.id = i, .pos = {as<f32>(i % 20), -3.0F - as<f32>(i / 20)}, .radius = 0.4F};
    }
    bodies.push_back({.id = 1'000, .pos = {15.0F, 0.0F}, .radius = 1.0F, .weight = IMMOVABLE});
    bodies.push_back({.id = 1'001, .move = {30.0F, 0.0F}, .radius = 0.4F});
    separate(bodies);
    EXPECT_NEAR(bodies.back().pos.x, 15.0F - 1.4F, 1e-4F);
}

TEST(Crowd, WalkingInALineIsSmooth) {
    // The last one is faster than the others, and may not stumble into them.
    std::vector<CircleBody> bodies(10);
    for (u64 i = 0; i < 10; ++i) {
        bodies[i] = {.id = i, .pos = {-0.8F * as<f32>(i), 0.0F}, .radius = 0.4F};
    }
    const auto walk = [&](int steps) {
        vec2f range{1.0F, 0.0F};
        for (int step = 0; step < steps; ++step) {
            const auto before = bodies;
            for (CircleBody& b : bodies) {
                b.move = {b.id == 9 ? 0.05F : 0.03F, 0.0F};
            }
            separate(bodies);
            for (usize i = 0; i < bodies.size(); ++i) {
                const f32 moved = bodies[i].pos.x - before[i].pos.x;
                range = {std::min(range.x, moved), std::max(range.y, moved)};
            }
        }
        return range;
    };
    walk(100);
    const vec2f range = walk(50);
    EXPECT_NEAR(range.x, 0.03F, 1e-4F);
    EXPECT_NEAR(range.y, 0.03F, 1e-4F);
}

TEST(Crowd, OnlyThoseWhoAgreePushEachOther) {
    constexpr u32 ENEMY = 1;
    constexpr u32 PLAYER = 2;
    constexpr u32 WATER = 4;
    constexpr u32 FENCE = 8;
    const auto are_apart = [](const CircleBody& a, const CircleBody& b) {
        std::vector<CircleBody> bodies{a, b};
        bodies[0].id = 1;
        separate(bodies);
        return bodies[0].pos != bodies[1].pos;
    };
    const CircleBody enemy{.layers = ENEMY};
    const CircleBody ghost{.layers = ENEMY, .stops_at = WATER};
    const CircleBody dash{.layers = PLAYER, .stops_at = 0};
    EXPECT_TRUE(are_apart(enemy, enemy));
    EXPECT_FALSE(are_apart(enemy, ghost));
    EXPECT_FALSE(are_apart(ghost, enemy));
    EXPECT_FALSE(are_apart(enemy, dash));

    // The same for walls: a river with a fence in front of it, and another river on the other side
    const std::vector<Wall> walls{{.from = {2.0F, -9.0F}, .to = {2.0F, 9.0F}, .layers = WATER},
                                  {.from = {1.0F, -9.0F}, .to = {1.0F, 9.0F}, .layers = FENCE},
                                  {.from = {-1.0F, -9.0F}, .to = {-1.0F, 9.0F}, .layers = WATER}};
    std::vector<CircleBody> bodies{{.id = 1, .stops_at = ENEMY},
                                   {.id = 2, .pos = {0.0F, 2.0F}, .stops_at = WATER},
                                   {.id = 3, .pos = {0.0F, 4.0F}, .stops_at = FENCE},
                                   {.id = 4, .pos = {0.0F, 6.0F}, .layers = 0}};
    for (CircleBody& b : bodies) {
        b.move = {3.0F, 0.0F};
    }
    separate(bodies, walls);
    EXPECT_EQ(bodies[0].pos, (vec2f{3.0F, 0.0F})) << "It flies.";
    EXPECT_NEAR(bodies[1].pos.x, 1.5F, 1e-5F);
    EXPECT_NEAR(bodies[2].pos.x, 0.5F, 1e-5F);
    EXPECT_NEAR(bodies[3].pos.x, 0.5F, 1e-5F);
}

TEST(Crowd, SlidesAlongWallsAndIntoCorners) {
    const auto walls = roomOf({{0.0F, 0.0F}, {10.0F, 0.0F}, {10.0F, 6.0F}, {0.0F, 6.0F}});
    const auto end_of = [&](vec2f pos, vec2f move, int steps) {
        std::vector<CircleBody> bodies{{.id = 1, .pos = pos, .radius = 0.5F}};
        for (int i = 0; i < steps; ++i) {
            bodies[0].move = move;
            separate(bodies, walls);
        }
        return bodies[0].pos;
    };
    const auto expect_near = [](vec2f a, vec2f b) { EXPECT_NEAR(glm::distance(a, b), 0.0F, 1e-3F) << fmt::format("{} and {}", a, b); };
    expect_near(end_of({5.0F, 0.6F}, {0.03F, -0.04F}, 50), {6.5F, 0.5F});
    expect_near(end_of({5.0F, 3.0F}, {0.3F, 0.4F}, 100), {9.5F, 5.5F});
    expect_near(end_of({5.0F, 3.0F}, {1'000.0F, 700.0F}, 1), {9.5F, 5.5F});  // A dash
    // Around the inner corner of an L
    const auto l = roomOf({{0.0F, 0.0F}, {20.0F, 0.0F}, {20.0F, 20.0F}, {15.0F, 20.0F}, {14.0F, 5.0F}, {0.0F, 5.0F}});
    std::vector<CircleBody> dash{{.id = 1, .pos = {2.0F, 2.0F}, .move = {20.0F, 14.0F}, .radius = 0.5F}};
    separate(dash, l);
    EXPECT_GT(dash[0].pos.x, 15.0F);
    EXPECT_GT(dash[0].pos.y, 5.0F);
    expect_near(end_of({0.1F, 3.0F}, {0.0F, 0.0F}, 1), {0.5F, 3.0F});    // Set down in the wall
    expect_near(end_of({-0.1F, 3.0F}, {0.0F, 0.0F}, 1), {-0.5F, 3.0F});  // Outside it belongs outside.
}

TEST(Crowd, APlaceThatIsTooNarrowIsNoWayOut) {
    // Between two walls closer to each other than a body is wide, and in a very sharp corner
    const std::vector<Wall> walls{
        {.from = {-5.0F, 0.0F}, .to = {5.0F, 0.0F}}, {.from = {-5.0F, 0.3F}, .to = {5.0F, 0.3F}}, {.from = {5.0F, 0.0F}, .to = {-5.0F, -1.0F}}};
    std::vector<CircleBody> bodies{{.id = 1, .pos = {0.0F, 0.1F}, .radius = 0.4F}, {.id = 2, .pos = {0.0F, -0.2F}, .radius = 0.4F}};
    for (int i = 0; i < 100; ++i) {
        bodies[0].move = {0.03F, i % 2 == 0 ? 0.5F : -0.5F};
        bodies[1].move = {0.05F, 0.0F};
        separate(bodies, walls);
        EXPECT_GT(bodies[0].pos.y, 0.0F);
        EXPECT_LT(bodies[0].pos.y, 0.3F);
        EXPECT_LT(bodies[1].pos.y, 0.0F);
        EXPECT_GT(bodies[1].pos.y, -0.5F + (bodies[1].pos.x * 0.1F));
    }
}

TEST(Crowd, NobodyGetsThroughAWall) {
    f32 deepest = 0.0F;
    for (u64 seed = 0; seed < 25; ++seed) {
        SCOPED_TRACE(seed);
        RNG rng{seed};
        const vec2f center = seed % 3 == 0 ? vec2f{10'000.0F, 5'000.0F} : vec2f{0.0F, 0.0F};
        const auto corners = anyRoom(center, {3.0F, 9.0F}, rng);
        const auto walls = roomOf(corners);
        const f32 speed = std::array{0.0F, 0.05F, 0.5F, 5.0F, 1'000.0F}[seed % 5];
        auto bodies = crowdAround(center, rng.rngu(1, 60), 0.5F, rng);
        for (CircleBody& b : bodies) {
            b.radius = rng.rngf(0.2F, 0.6F);
            b.weight = rng.rngf(1.0F, 100.0F);
        }
        for (int step = 0; step < 30; ++step) {
            for (CircleBody& b : bodies) {
                b.move = vec2f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F)} * speed;
            }
            separate(bodies, walls);
            for (const CircleBody& b : bodies) {
                ASSERT_TRUE(isInside(corners, b.pos)) << "body " << b.id << " in step " << step;
            }
        }
        for (const CircleBody& b : bodies) {
            for (const Wall& wall : walls) {
                deepest = std::max(deepest, depthIn(wall, b) / b.radius);
            }
        }
    }
    EXPECT_LT(deepest, 0.5F) << "Only in sharp corners";
}

TEST(Crowd, RoundingBringsNobodyThroughAWall) {
    // At 10,000 a float has steps of a millimetre, and in a sharp corner a wall is closer than that.
    const std::vector<vec2f> corners{{10'000.0F, -10'000.0F}, {9'993.67969F, -9'992.25F}, {9'993.2832F, -9'992.5918F}};
    std::vector<CircleBody> bodies{{.id = 1, .pos = {9'995.05957F, -9'994.25586F}, .move = {0.0326037407F, -0.0379077308F}, .radius = 0.4F}};
    ASSERT_TRUE(isInside(corners, bodies[0].pos));
    separate(bodies, roomOf(corners));
    EXPECT_TRUE(isInside(corners, bodies[0].pos));
}

TEST(Crowd, NobodyIsPressedThroughAWall) {
    // Tiny rooms full of pieces of walls, where nobody has room and all are pushed from everywhere
    for (u64 seed = 0; seed < 2'000; ++seed) {
        RNG rng{seed};
        const auto corners = anyRoom({0.0F, 0.0F}, {0.3F, 2.5F}, rng);
        auto walls = roomOf(corners);
        for (u64 i = rng.rngu(0, 12); i > 0; --i) {
            const vec2f pos{rng.rngf(-2.0F, 2.0F), rng.rngf(-2.0F, 2.0F)};
            walls.push_back({.from = pos, .to = pos + vec2f{rng.rngf(-0.6F, 0.6F), rng.rngf(-0.6F, 0.6F)}});
        }
        rng.shuffle(std::span{walls});
        auto bodies = crowdAround({0.0F, 0.0F}, 5, 1.0F, rng);
        for (CircleBody& b : bodies) {
            b.radius = rng.rngf(0.05F, 0.6F);
        }
        const auto before = bodies;
        separate(bodies, walls);
        for (usize i = 0; i < bodies.size(); ++i) {
            ASSERT_EQ(isInside(corners, before[i].pos), isInside(corners, bodies[i].pos)) << "seed " << seed << ", body " << i;
        }
    }
}

TEST(Crowd, AWayIsFreeUntilTheFirstWall) {
    constexpr u32 STONE = 1;
    constexpr u32 FENCE = 2;
    const std::vector<Wall> walls{{.from = {4.0F, 1.0F}, .to = {4.0F, -1.0F}, .layers = STONE}, {.from = {2.0F, -1.0F}, .to = {2.0F, 1.0F}, .layers = FENCE}};
    EXPECT_EQ(freeWay({0.0F, 0.0F}, {8.0F, 0.0F}, walls), 0.25F);
    EXPECT_EQ(freeWay({0.0F, 0.0F}, {8.0F, 0.0F}, walls, STONE), 0.5F);
    EXPECT_EQ(freeWay({8.0F, 0.0F}, {-8.0F, 0.0F}, walls), 0.25F) << "from the other side";
    EXPECT_EQ(freeWay({0.0F, 0.0F}, {1.9F, 0.0F}, walls), 1.0F) << "ends in front of it";
    EXPECT_EQ(freeWay({0.0F, 1.1F}, {8.0F, 1.1F}, walls), 1.0F) << "goes past";
    EXPECT_EQ(freeWay({0.0F, 0.0F}, {8.0F, nan<f32>()}, walls), 1.0F);
    EXPECT_EQ(freeWay({0.0F, 0.0F}, {8.0F, 0.0F}, {}), 1.0F);
    // There is no gap where two walls meet.
    EXPECT_EQ(freeWay({5.0F, 3.0F}, {15.0F, 9.0F}, roomOf({{0.0F, 0.0F}, {10.0F, 0.0F}, {10.0F, 6.0F}, {0.0F, 6.0F}})), 0.5F);
}

TEST(Crowd, NumbersThatMakeNoSenseHarmNobody) {
    const vec2f nowhere{nan<f32>(), 0.0F};
    const CircleBody good{.id = 100, .pos = {0.2F, 0.0F}};
    const std::array bad{CircleBody{.pos = nowhere},       CircleBody{.pos = {inf<f32>(), 0.0F}},  CircleBody{.pos = {0.0F, -1e30F}},
                         CircleBody{.move = nowhere},      CircleBody{.move = {inf<f32>(), 0.0F}}, CircleBody{.radius = -1.0F},
                         CircleBody{.radius = nan<f32>()}, CircleBody{.radius = inf<f32>()},       CircleBody{.weight = 0.0F},
                         CircleBody{.weight = -1.0F},      CircleBody{.weight = nan<f32>()}};
    std::vector<CircleBody> bodies{bad.begin(), bad.end()};
    bodies.push_back(good);
    bodies.push_back({.id = 101});
    const std::vector<Wall> walls{{.from = nowhere, .to = {1.0F, 0.0F}},
                                  {.from = {-inf<f32>(), 0.0F}, .to = {inf<f32>(), 0.0F}},
                                  {.from = {-2.0F, 9.0F}, .to = {-2.0F, -9.0F}},
                                  {.from = {1.5F, 0.0F}, .to = {1.5F, 0.0F}}};  // Only a point
    for (int i = 0; i < 100; ++i) {
        separate(bodies, walls);
    }
    for (usize i = 0; i < bad.size(); ++i) {
        EXPECT_TRUE(bodies[i].pos == bad[i].pos || std::isnan(bad[i].pos.x)) << i;
    }
    const std::vector<CircleBody> rest{bodies.end() - 2, bodies.end()};
    EXPECT_LT(deepestOverlap(rest), 0.0101F);
    EXPECT_NEAR(rest[0].pos.x, 0.6F, 0.02F);

    // Allowed, but strange: all have the same id, no size, or are as large as it gets.
    std::vector<CircleBody> strange(20);
    for (int i = 0; i < 6; ++i) {
        strange.push_back({.id = 1, .pos = {0.1F, 0.0F}, .radius = 0.0F});
        strange.push_back({.id = 2, .pos = {1e7F, 1e7F}, .move = {-1e7F, 1e7F}, .radius = 1e7F, .weight = 1e-40F});
    }
    for (int i = 0; i < 20; ++i) {
        separate(strange, walls);
    }
    for (const CircleBody& b : strange) {
        EXPECT_TRUE(std::isfinite(b.pos.x) && std::isfinite(b.pos.y));
    }
    separate({}, walls);
    separate({});
}

TEST(Crowd, NeedsNoMemoryAfterTheStart) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count";
    }
    RNG rng{8};
    auto bodies = crowdAround({}, 300, 4.0F, rng);
    const auto walls = roomOf({{-5.0F, -5.0F}, {5.0F, -5.0F}, {5.0F, 5.0F}, {-5.0F, 5.0F}});
    const auto step = [&] {
        walkTo(bodies, {9.0F, 9.0F});
        separate(bodies, walls);
    };
    for (int i = 0; i < 30; ++i) {
        step();
    }
    const u32 before = threadAllocations();
    for (int i = 0; i < 30; ++i) {
        step();
    }
    EXPECT_EQ(threadAllocations(), before);
}
