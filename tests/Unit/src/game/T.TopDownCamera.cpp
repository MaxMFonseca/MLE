#include <algorithm>
#include <functional>
#include <numbers>
#include <vector>

#include "TestUtils.h"
#include "mle/game/TopDownCamera.h"
#include "mle/utils/RNG.h"

namespace {
constexpr vec2f SCREEN{1920.0F, 1080.0F};
constexpr f32 HALF_PI = std::numbers::pi_v<f32> / 2.0F;

/// Where the middle of the picture is on the plane at z.
vec3f lookedAt(const TopDownCamera& view, f32 z = 0.0F) {
    const Ray3f ray = view.camera().ray(SCREEN * 0.5F, SCREEN);
    return ray.at(ray.intersect(Plane{vec3f{0.0F, 0.0F, 1.0F}, z}).value_or(-1.0F));
}

vec2f pixelOf(const TopDownCamera& view, vec3f point) {
    return view.camera().project(point, SCREEN).value_or(vec2f{nan<f32>()});
}

void expectNear(vec3f a, vec3f b, f32 eps = 1e-3F) {
    EXPECT_NEAR(glm::distance(a, b), 0.0F, eps) << fmt::format("{} and {}", a, b);
}

/// 30, 60 and 144 pictures per second, and steps of all sizes. Each list is one half of a second.
std::vector<std::vector<f32>> frameRates() {
    std::vector<std::vector<f32>> ret;
    for (const int fps : {30, 60, 144}) {
        ret.emplace_back(fps / 2, 1.0F / as<f32>(fps));
    }
    RNG rng{5};
    std::vector<f32> uneven;
    f32 rest = 0.5F;
    while (rest > 0.0F) {
        uneven.push_back(std::min(rest, rng.maybe(0.1F) ? 0.1F : rng.rngf(0.0005F, 0.03F)));
        rest -= uneven.back();
    }
    ret.push_back(uneven);
    return ret;
}
}  // namespace

TEST(TopDownCamera, StartsAtItsTarget) {
    TopDownCamera view{{.yaw = 0.0F, .pitch = 1.0F, .distance = 20.0F}};
    view.follow({100.0F, 50.0F, 2.0F});
    view.update(0.016F);
    expectNear(lookedAt(view, 2.0F), {100.0F, 50.0F, 2.0F});
    expectNear(view.camera().pos, {100.0F, 50.0F - (20.0F * std::cos(1.0F)), 2.0F + (20.0F * std::sin(1.0F))});
    EXPECT_GT(pixelOf(view, {101.0F, 50.0F, 2.0F}).x, SCREEN.x * 0.5F) << "x is on the right";
}

TEST(TopDownCamera, IsAtTheSamePlaceAtEveryFrameRate) {
    std::vector<std::vector<vec3f>> places;
    for (const auto& steps : frameRates()) {
        auto& ret = places.emplace_back();
        TopDownCamera view{{.look_ahead = 3.0F, .shake_time = 2.0F, .seed = 9}};
        vec3f player{1.0F, 2.0F, 0.0F};
        view.follow(player);
        view.update(0.0F);
        const auto half_second = [&](vec3f speed, f32 turn) {
            for (const f32 dt : steps) {
                player += speed * dt;
                view.follow(player);
                view.turn(turn * dt, 0.3F * turn * dt);
                view.update(dt);
            }
        };
        const auto look = [&] {
            ret.push_back(view.camera().pos);
            ret.push_back(view.camera().pos + (view.camera().turn * vec3f{0.0F, 20.0F, 0.0F}));
        };
        // In the middle of running, climbing and turning
        half_second({6.0F, -2.0F, 1.0F}, 1.5F);
        look();
        half_second({0.0F, 8.0F, 0.0F}, -4.0F);
        look();
        // In the middle of a push and a shake, after another shake that has ended between two pictures
        view.shake(0.21F);
        half_second({0.0F, 8.0F, 0.0F}, 0.0F);
        view.push({0.5F, 0.0F});
        view.shake(1.0F);
        half_second({0.0F, 0.0F, 0.0F}, 0.0F);
        look();
        // What comes all at once needs a moment. When it came between two pictures nobody knows.
        view.zoom(-5.0F);
        view.lookAhead({0.7F, -0.7F});
        player.x += 10.0F;
        for (int i = 0; i < 5; ++i) {
            half_second({0.0F, 0.0F, 0.0F}, 0.0F);
        }
        look();
    }
    for (usize i = 1; i < places.size(); ++i) {
        for (usize k = 0; k < places[i].size(); ++k) {
            EXPECT_NEAR(glm::distance(places[i][k], places[0][k]), 0.0F, 1e-3F) << "rate " << i << ", place " << k;
        }
    }
}

TEST(TopDownCamera, FollowsSmoothlyAndArrives) {
    TopDownCamera view{{.follow_half_life = 0.1F}};
    view.update(0.0F);
    view.follow({8.0F, 0.0F, 0.0F});
    f32 last = 0.0F;
    f32 largest_step = 0.0F;
    for (int i = 0; i < 200; ++i) {
        view.update(0.01F);
        const f32 x = lookedAt(view).x;
        EXPECT_GE(x, last - 1e-4F) << "never back";
        largest_step = std::max(largest_step, x - last);
        last = x;
    }
    EXPECT_LT(largest_step, 1.0F);
    EXPECT_NEAR(last, 8.0F, 1e-3F);

    // A target that keeps running stays in the picture: it is ahead by what the camera needs to come close.
    f32 player = 8.0F;
    for (int i = 0; i < 200; ++i) {
        player += 0.06F;
        view.follow({player, 0.0F, 0.0F});
        view.update(0.01F);
    }
    EXPECT_NEAR(player - lookedAt(view).x, 6.0F * 0.1F / std::numbers::ln2_v<f32>, 1e-2F);
}

TEST(TopDownCamera, IsThereAtOnceWithoutAHalfLife) {
    for (const f32 half_life : {0.0F, -1.0F}) {
        TopDownCamera view{{.follow_half_life = half_life, .turn_half_life = half_life}};
        view.update(0.0F);
        view.follow({8.0F, 3.0F, 0.0F});
        view.zoom(5.0F);
        view.update(0.001F);
        expectNear(lookedAt(view), {8.0F, 3.0F, 0.0F});
        EXPECT_NEAR(glm::distance(view.camera().pos, {8.0F, 3.0F, 0.0F}), 25.0F, 1e-3F);
    }
}

TEST(TopDownCamera, TurnsAndZoomsWithinItsLimits) {
    TopDownCamera view{{.pitch = 1.0F, .distance = 20.0F, .pitch_range = {0.8F, 1.4F}, .distance_range = {10.0F, 30.0F}}};
    const auto settle = [&] {
        for (int i = 0; i < 100; ++i) {
            view.update(0.02F);
        }
    };
    view.turn(HALF_PI);  // To the left: it looks against x now, and stands at the other side.
    settle();
    expectNear(view.camera().pos, {20.0F * std::cos(1.0F), 0.0F, 20.0F * std::sin(1.0F)});
    view.turn(0.0F, 9.0F);
    view.zoom(-100.0F);
    settle();
    EXPECT_NEAR(glm::length(view.camera().pos), 10.0F, 1e-3F);
    EXPECT_NEAR(view.camera().pos.z, 10.0F * std::sin(1.4F), 1e-3F);
    view.turn(0.0F, -9.0F);
    view.zoom(100.0F);
    settle();
    EXPECT_NEAR(view.camera().pos.z, 30.0F * std::sin(0.8F), 1e-3F);

    // Turning in the same direction for a long time loses nothing.
    const vec3f start = view.camera().pos;
    f32 largest_step = 0.0F;
    for (int i = 0; i < 20'000; ++i) {
        const vec3f before = view.camera().pos;
        view.turn(HALF_PI * 0.01F);
        view.update(0.016F);
        largest_step = std::max(largest_step, glm::distance(before, view.camera().pos));
    }
    EXPECT_LT(largest_step, HALF_PI * 0.011F * 30.0F);
    settle();
    expectNear(view.camera().pos, start, 0.05F);
}

TEST(TopDownCamera, SaysHowItStandsForTheNextStart) {
    TopDownCamera view{{.yaw = 0.5F, .distance = 20.0F, .distance_range = {8.0F, 25.0F}}};
    view.update(0.0F);
    view.turn(0.75F);
    view.zoom(100.0F);
    EXPECT_FLOAT_EQ(view.yaw(), 1.25F);
    EXPECT_FLOAT_EQ(view.distance(), 25.0F);
    for (int i = 0; i < 100; ++i) {
        view.update(0.1F);
    }
    TopDownCamera again{{.yaw = view.yaw(), .distance = view.distance()}};
    again.update(0.0F);
    expectNear(again.camera().pos, view.camera().pos);
    // Whole circles are left out, so the number stays small.
    view.turn(100.0F * std::numbers::pi_v<f32>);
    EXPECT_NEAR(view.yaw(), 1.25F, 1e-4F);
}

TEST(TopDownCamera, MayLookStraightDown) {
    TopDownCamera view{{.yaw = HALF_PI, .pitch = HALF_PI, .pitch_range = {0.5F, HALF_PI}}};
    view.update(0.0F);
    expectNear(view.camera().pos, {0.0F, 0.0F, 20.0F});
    EXPECT_LT(pixelOf(view, {-1.0F, 0.0F, 0.0F}).y, SCREEN.y * 0.45F) << "the turn still counts";
}

TEST(TopDownCamera, LooksAheadOnTheScreen) {
    TopDownCamera view{{.yaw = 2.0F, .look_ahead = 3.0F}};
    const auto player_pixel = [&](vec2f direction) {
        view.lookAhead(direction);
        view.jump();
        view.update(0.01F);
        EXPECT_NEAR(glm::length(lookedAt(view)), glm::length(direction) > 0.5F ? 3.0F : 0.0F, 1e-3F);
        return pixelOf(view, {0.0F, 0.0F, 0.0F}) - (SCREEN * 0.5F);
    };
    EXPECT_NEAR(glm::length(player_pixel({0.0F, 0.0F})), 0.0F, 0.1F);
    // The cursor is on the right, so the player moves to the left. Behind the edge of the screen there is no more than at the edge.
    EXPECT_LT(player_pixel({1.0F, 0.0F}).x, -50.0F);
    EXPECT_NEAR(player_pixel({7.0F, 0.0F}).y, 0.0F, 0.1F);
    EXPECT_LT(player_pixel({0.0F, 1.0F}).y, -50.0F);
    EXPECT_NEAR(player_pixel({0.0F, -1.0F}).x, 0.0F, 0.1F);
}

TEST(TopDownCamera, StaysInTheMap) {
    TopDownCamera view{{.look_ahead = 5.0F, .limits = Rectf{-10.0F, -20.0F, 20.0F, 40.0F}}};
    view.follow({9.0F, 0.0F, 0.0F});
    view.lookAhead({1.0F, 0.0F});
    view.update(0.0F);
    expectNear(lookedAt(view), {10.0F, 0.0F, 0.0F});
    view.follow({-300.0F, 300.0F, 0.0F});
    for (int i = 0; i < 100; ++i) {
        view.update(0.02F);
        const vec3f p = lookedAt(view);
        EXPECT_TRUE((Rectf{-10.001F, -20.001F, 20.002F, 40.002F}.contains(vec2f{p})));
    }
    expectNear(lookedAt(view), {-10.0F, 20.0F, 0.0F});

    // Another room: it goes there and does not jump.
    view.setLimits(Rectf{0.0F, 0.0F, 5.0F, 5.0F});
    view.update(0.01F);
    EXPECT_LT(lookedAt(view).x, -8.0F);
    view.jump();
    view.update(0.01F);
    expectNear(lookedAt(view), {0.0F, 5.0F, 0.0F});
    view.setLimits({});
    view.jump();
    view.update(0.01F);
    EXPECT_GT(lookedAt(view).y, 200.0F);
}

TEST(TopDownCamera, StaysAboveTheGround) {
    // A steep hill, right where the camera would be
    const Heightfield ground{{.origin = {-20.0F, -20.0F}, .cell = 10.0F, .size = {3, 2}}, {0.0F, 0.0F, 60.0F, 0.0F, 0.0F, 0.0F}};
    TopDownCamera view{{.pitch = 0.8F, .distance = 20.0F, .shake_size = 3.0F, .above_ground = 2.0F}};
    view.update(0.0F);
    const vec3f without = view.camera().pos;
    ASSERT_LT(without.z, ground.height(vec2f{without}));

    view.update(0.0F, &ground);
    const vec3f pos = view.camera().pos;
    EXPECT_FLOAT_EQ(pos.z, ground.height(vec2f{without}) + 2.0F);
    expectNear(vec3f{pos.x, pos.y, 0.0F}, vec3f{without.x, without.y, 0.0F});
    expectNear(lookedAt(view), {0.0F, 0.0F, 0.0F});  // Still at the same thing
    view.shake(1.0F);
    for (int i = 0; i < 30; ++i) {
        view.update(0.01F, &ground);
        EXPECT_GE(view.camera().pos.z, ground.height(vec2f{view.camera().pos}) + 1.999F);
    }
}

TEST(TopDownCamera, ShakesTheSameForTheSameSeed) {
    const auto shakes = [](u64 seed, f32 strength) {
        TopDownCamera view{{.shake_size = 1.0F, .shake_time = 0.5F, .seed = seed}};
        view.update(0.0F);
        view.shake(strength);
        std::vector<vec3f> ret;
        for (int i = 0; i < 60; ++i) {
            view.update(0.01F);
            ret.push_back(lookedAt(view));
        }
        return ret;
    };
    const auto size_of = [](const std::vector<vec3f>& places) {
        return glm::length(*std::ranges::max_element(places, {}, [](vec3f p) { return glm::length(p); }));
    };
    const auto first = shakes(1, 1.0F);
    EXPECT_EQ(first, shakes(1, 1.0F));
    EXPECT_NE(first, shakes(2, 1.0F));
    EXPECT_GT(size_of(first), 0.3F);
    EXPECT_LT(size_of(first), 1.42F);
    EXPECT_LT(size_of(shakes(1, 0.3F)), 0.15F) << "small ones are much smaller";
    EXPECT_EQ(first, shakes(1, 50.0F)) << "more than 1 is 1";
    // It ends, and then nothing is left of it.
    TopDownCamera quiet;
    quiet.update(0.0F);
    for (usize i = 50; i < first.size(); ++i) {
        EXPECT_EQ(first[i], lookedAt(quiet));
    }
    EXPECT_NE(first[40], lookedAt(quiet));
    // Every picture is close to the one before.
    for (usize i = 1; i < first.size(); ++i) {
        EXPECT_LT(glm::distance(first[i], first[i - 1]), 0.8F);
    }
}

TEST(TopDownCamera, ComesBackAfterAPush) {
    TopDownCamera view{{.push_half_life = 0.1F}};
    view.update(0.0F);
    view.push({1.0F, 0.0F});
    view.push({1.0F, -4.0F});
    view.update(0.0F);
    expectNear(lookedAt(view), {2.0F, -4.0F, 0.0F});
    view.update(0.1F);
    expectNear(lookedAt(view), {1.0F, -2.0F, 0.0F});
    view.update(5.0F);
    expectNear(lookedAt(view), {0.0F, 0.0F, 0.0F});
}

TEST(TopDownCamera, StaysExactFarAwayFromTheMiddleOfTheWorld) {
    TopDownCamera near;
    TopDownCamera far;
    const vec3f far_away{8'192.0F, -8'192.0F, 0.0F};
    for (int i = 0; i < 100; ++i) {
        const vec3f p{as<f32>(i) * 0.125F, 0.0F, 0.0F};
        near.follow(p);
        far.follow(far_away + p);
        near.update(0.016F);
        far.update(0.016F);
        ASSERT_LT(glm::distance(far.camera().pos - far_away, near.camera().pos), 2e-3F);
    }
}

TEST(TopDownCamera, AJumpEndsAllMovement) {
    TopDownCamera view;
    view.update(0.01F);
    view.push({5.0F, 0.0F});
    view.shake(1.0F);
    view.follow({3.0F, 4.0F, 0.0F});
    view.jump();
    view.update(0.01F);
    expectNear(lookedAt(view), {3.0F, 4.0F, 0.0F});
}

TEST(TopDownCamera, NeverFollowsWithAnEndlessHalfLife) {
    TopDownCamera view{{.follow_half_life = inf<f32>()}};
    view.update(0.01F);
    for (int i = 1; i < 5; ++i) {
        view.follow({as<f32>(i), 0.0F, 0.0F});
        view.update(0.01F);
        expectNear(lookedAt(view), {0.0F, 0.0F, 0.0F});
    }
}

TEST(TopDownCamera, SurvivesNonsense) {
    const std::vector<f32> bad{nan<f32>(), inf<f32>(), -inf<f32>(), max<f32>(), -max<f32>(), 1e30F, -1e30F, 1e7F, -1e7F, 0.0F, -1.0F, 1e-45F};
    const auto finite = [](const TopDownCamera& view) {
        const Camera& c = view.camera();
        return std::isfinite(glm::length(c.pos)) && std::abs(glm::length(c.turn) - 1.0F) < 1e-3F;
    };
    const Heightfield ground;
    for (const f32 a : bad) {
        for (const f32 b : bad) {
            TopDownCamera view;
            view.update(0.01F);
            const std::vector<std::function<void()>> calls{
                [&] { view.follow({a, b, 1.0F}); }, [&] { view.follow({1.0F, b, a}); }, [&] { view.turn(a, b); }, [&] { view.zoom(a); },
                [&] { view.lookAhead({a, b}); },    [&] { view.push({a, b}); },         [&] { view.shake(a); },   [&] { view.update(a, &ground); },
            };
            for (const auto& call : calls) {
                call();
                view.update(0.01F, &ground);
                EXPECT_TRUE(finite(view)) << a << " " << b;
            }
            // Whatever has happened, it finds back.
            view.follow({5.0F, 0.0F, 0.0F});
            view.lookAhead({0.0F, 0.0F});
            for (int i = 0; i < 200; ++i) {
                view.update(0.1F, &ground);
            }
            EXPECT_NEAR(lookedAt(view).x, 5.0F, 0.01F) << a << " " << b;

            // Settings come from files of the game.
            for (const TopDownCamera::CI& ci : {TopDownCamera::CI{.yaw = a, .pitch = b},
                                                {.distance = a, .fov = b},
                                                {.pitch_range = {a, b}, .distance_range = {b, a}},
                                                {.follow_half_life = a, .turn_half_life = b},
                                                {.push_half_life = a, .look_ahead = b},
                                                {.shake_size = a, .shake_time = b},
                                                {.above_ground = a, .limits = Rectf{a, b, 1.0F, b}}}) {
                TopDownCamera wrong{ci};
                wrong.lookAhead({1.0F, 1.0F});
                wrong.push({1.0F, 1.0F});
                wrong.shake(1.0F);
                for (int i = 0; i < 5; ++i) {
                    wrong.follow({as<f32>(i), 0.0F, 0.0F});
                    wrong.turn(1.0F, 1.0F);
                    wrong.zoom(1.0F);
                    wrong.update(0.01F, &ground);
                    EXPECT_TRUE(finite(wrong)) << a << " " << b;
                }
            }
        }
    }
}
