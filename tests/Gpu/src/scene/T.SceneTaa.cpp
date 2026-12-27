#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "SceneTest.h"
#include "mle/game/GameClock.h"

// Pictures one after the other, each mixed with those before it.

namespace {
class SceneTaaTest : public SceneTest {
  protected:
    SceneTaaTest() { remembers_ = true; }

    /// The next picture, after so many steps of the game
    [[nodiscard]] SceneShot next(vec2u size, f32 alpha = 1.0F, f64 steps = 1.0) {
        time_ += steps / as<f64>(GameClock::STEPS_PER_SECOND);
        return shoot(size, alpha, time_);
    }
    /// The same one without TAA. The next one remembers nothing.
    [[nodiscard]] SceneShot sharp(vec2u size) {
        const Setting off{"gfx.taa", "false"};
        const Setting too{"gfx.steady_edges", "false"};
        return shoot(size, 1.0F, time_);
    }
    [[nodiscard]] static f32 brightness(const SceneShot& shot) {
        f32 ret = 0.0F;
        for (const vec4f& pixel : shot.images.at("seen")) {
            ret += (pixel.r + pixel.g + pixel.b) / as<f32>(shot.images.at("seen").size());
        }
        return ret;
    }

    Setting taa_{"gfx.taa", "true"};
    f64 time_ = 50'000.0;  // Somebody has played all day.
};
}  // namespace

TEST_F(SceneTaaTest, KnowsHowFarEverythingMovesInThePicture) {
    constexpr vec2u SIZE{640, 360};
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    // All of them go on in the same way: a box, a character that also changes its shape, and what is in its hand
    const auto box_at = [](f32 step) { return vec3f{-6.0F + (0.2F * step), 4.0F - (0.1F * step), 1}; };
    const auto body_at = [](f32 step) { return vec3f{0.05F * step, -3, 1}; };
    constexpr f32 CLIP_STEP = 0.02F;  // In a second, its hand moves by 4 along x. The corners of its body move by three quarters of that.
    scene_.models.push_back({.model = boxes_[0], .place = cook::Transform{.position = box_at(0)}});
    const auto character = model("robot.glb", robot(materialOf(looks_[0])));
    scene_.models.push_back({.model = character, .place = cook::Transform{.position = body_at(0)}});
    const u32 arm = as<u32>(character->skeleton()->joints.size() - 1);
    scene_.models.push_back({.model = boxes_[0], .place = cook::Transform{.position = {2, 2, 0}, .scale = vec3f{0.5F}}, .held_by = 2, .joint = arm});
    scene_.models[2].anim.play(Assets::i().clip("robot.glb#Right"));
    settle();
    const auto tops = [&](f32 step) {
        const f32 clip = CLIP_STEP * step;
        return std::array{box_at(step) + vec3f{0, 0, 1}, body_at(step) + vec3f{3.0F * clip, 0, 1}, body_at(step) + vec3f{2.0F + (4.0F * clip), 0, 1.5F}};
    };
    const auto camera_at = [](f32 step) { return gameCamera({0.03F * step, 0.02F * step, 0}); };

    f32 step = 0.0F;
    f32 last = 0.0F;
    const auto advance = [&] {
        step += 1.0F;
        scene_.camera.move(camera_at(step));
        scene_.models[1].place.move(cook::Transform{.position = box_at(step)});
        scene_.models[2].place.move(cook::Transform{.position = body_at(step)});
        scene_.models[2].anim.advance(CLIP_STEP);
    };
    for (u32 i = 0; i < 10; ++i) {
        advance();
    }
    std::ignore = next(SIZE);
    last = step;
    // One step for each picture, two pictures in a step, and pictures that take longer
    for (const auto& [steps, alpha] : {std::pair{1, 1.0F}, {1, 0.5F}, {0, 1.0F}, {1, 0.25F}, {2, 0.75F}, {3, 1.0F}}) {
        for (i32 i = 0; i < steps; ++i) {
            advance();
        }
        const f32 now = step - 1.0F + alpha;
        const auto shot = next(SIZE, alpha, as<f64>(now) - as<f64>(last));
        const auto are = tops(now);
        const auto were = tops(last);
        for (usize i = 0; i < are.size(); ++i) {
            const vec2f at = camera_at(now).project(are[i], vec2f{SIZE}).value_or(vec2f{0.0F});
            const vec2f should = at - camera_at(last).project(were[i], vec2f{SIZE}).value_or(vec2f{0.0F});
            const vec2f is = shot.motion(vec2u{at});
            EXPECT_LT(glm::distance(is, should), 0.05F)
                << i << " with " << steps << " steps to " << alpha << ": " << is.x << ", " << is.y << " and not " << should.x << ", " << should.y;
        }
        EXPECT_EQ(shot.motion({20, 340}), vec2f{0.0F}) << "The ground stands.";
        last = now;
    }

    const auto shot = next(SIZE, 1.0F, 1000.0);
    EXPECT_LT(glm::length(shot.motion(vec2u{camera_at(step).project(tops(step)[0], vec2f{SIZE}).value_or(vec2f{0.0F})})), 1.0F) << "Nobody knows where it was.";
}

TEST_F(SceneTaaTest, ThinThingsDontFlickerWhenTheCameraMoves) {
    constexpr vec2u SIZE{320, 180};
    addLook({.albedo = vec3f{0.0F}});
    addLook({.albedo = vec3f{0.0F}, .emission = {4, 2, 1}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    scene_.day = {.sun_power = 0.0F, .sky_power = 0.0F};
    std::vector<vec3f> rods;  // Half as wide as a pixel
    for (u32 i = 0; i < 24; ++i) {
        rods.emplace_back((vec2f{vec2u{i % 6, i / 6}} * vec2f{3.1F, 2.3F}) - vec2f{8.0F, 3.5F}, 0.2F);
        box(rods.back(), {0.8F, 0.025F, 0.05F}, 1, glm::angleAxis(0.1F * as<f32>(i), vec3f{0, 0, 1}));
    }
    const auto flicker = [&] {
        std::array<std::vector<f32>, 2> before;
        f64 sum = 0.0;
        for (u32 step = 0; step < 24; ++step) {
            scene_.camera.move(gameCamera(vec3f{0.043F, 0.029F, 0.0F} * as<f32>(step)));
            const auto shot = next(SIZE);
            std::vector<f32> now;
            std::ranges::transform(rods, std::back_inserter(now), [&](vec3f rod) {
                f32 ret = 0.0F;
                for (u32 i = 0; i < 9; ++i) {
                    const f32 light = shot.at("seen", pixelOf(rod) + vec2u{i % 3, i / 3} - 1U).r;
                    ret += light / (1.0F + light);  // About as an eye sees it
                }
                return ret;
            });
            for (usize i = 0; step > 7 && i < rods.size(); ++i) {
                sum += std::abs(before[1][i] - (0.5F * (now[i] + before[0][i])));
            }
            before[0] = std::exchange(before[1], std::move(now));
        }
        return sum;
    };
    const f64 with = flicker();
    const Setting off{"gfx.taa", "false"};
    const Setting too{"gfx.steady_edges", "false"};
    const f64 without = flicker();
    EXPECT_LT(with, 0.4 * without) << with << " and " << without;
}

// The camera shakes, but nobody sees it, and the light is the same: also the indirect one, which has to know that all pixels are a little beside their place.
TEST_F(SceneTaaTest, StandingStillIsCalmAndAsBright) {
    constexpr vec2u SIZE{320, 180};
    indirect("MEDIUM");
    addBoxes(11, 40);
    SceneShot is;
    for (u32 i = 0; i < 24; ++i) {
        is = next(SIZE);
    }
    for (u32 i = 0; i < 8; ++i) {
        const auto after = next(SIZE);
        EXPECT_LT(wrong(after, is, "seen", 0.05F), 2.0F) << i;
        is = after;
    }
    const auto should = sharp(SIZE);
    EXPECT_NEAR(brightness(is), brightness(should), 0.01F * brightness(should));
    EXPECT_LT(wrong(is, should, "seen", 0.1F), 60.0F) << "Only edges are different, because they are smooth.";
}

TEST_F(SceneTaaTest, WhatMovesLeavesNoTrail) {
    constexpr vec2u SIZE{320, 180};
    indirect("MEDIUM");
    addLook({.albedo = {0.4F, 0.4F, 0.4F}});
    addLook({.albedo = {0.9F, 0.1F, 0.1F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({-4, 0, 1}, {0.7F, 0.7F, 1}, 1);
    scene_.day.sun_power = 0.0F;  // Its shadow may take a few pictures.
    SceneShot is;
    for (u32 i = 0; i < 16; ++i) {
        scene_.models[1].place.move(cook::Transform{.position = {-4.0F + (0.3F * as<f32>(i)), 0, 1}, .scale = {0.7F, 0.7F, 1}});
        is = next(SIZE);
    }
    const auto should = sharp(SIZE);
    // Where it was up to six pictures ago, there is only ground.
    for (u32 i = 3; i < 7; ++i) {
        const vec2u behind = pixelOf({0.5F - 0.8F - (0.3F * as<f32>(i)), -0.5F, 0});
        EXPECT_TRUE(near(vec3f{is.at("seen", behind)}, vec3f{should.at("seen", behind)}, 0.01F)) << i;
    }
    EXPECT_LT(wrong(is, should, "seen", 0.1F), 4.0F);
}

// Something goes away, a lamp goes on, and the camera jumps.
TEST_F(SceneTaaTest, NothingOldStays) {
    constexpr vec2u SIZE{320, 180};
    addLook({.albedo = {0.5F, 0.5F, 0.5F}});
    addLook({.albedo = vec3f{0.0F}, .emission = {5, 0, 0}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({0, 0, 1}, {2, 2, 1}, 1);
    // How much is wrong in the second picture after a change
    const auto after = [&](const auto& change) {
        for (u32 i = 0; i < 8; ++i) {
            std::ignore = next(SIZE);
        }
        change();
        std::ignore = next(SIZE);
        const auto is = next(SIZE);
        return wrong(is, sharp(SIZE), "seen", 0.1F);
    };
    EXPECT_LT(after([&] { scene_.models.pop_back(); }), 3.0F);
    EXPECT_LT(after([&] { scene_.lamps = {{.pos = {-3, 1, 2}, .power = 6.0F}}; }), 3.0F);
    EXPECT_LT(after([&] { scene_.camera = gameCamera({40, 10, 0}); }), 3.0F);
}

// It only takes a tenth of a second, so the first picture has to show it, and the first one after it has a normal body again. Only its edge, which is one
// pixel wide, may take a few pictures, like after every change of light.
TEST_F(SceneTaaTest, AFlashIsThereAtOnceAndGoneAtOnce) {
    constexpr vec2u SIZE{320, 180};
    indirect("MEDIUM");
    addLook({.albedo = {0.3F, 0.3F, 0.3F}});
    addLook({.albedo = {0.05F, 0.02F, 0.08F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({0, 0, 1}, {1, 1, 1}, 1);
    // How much is wrong in the first picture after a change
    const auto after = [&](const Color& flash) {
        for (u32 i = 0; i < 16; ++i) {
            std::ignore = next(SIZE);
        }
        scene_.models[1].flash = flash;
        const auto is = next(SIZE);
        const auto should = sharp(SIZE);
        const vec2u body = pixelOf({0, 0, 2});
        EXPECT_EQ(is.at("seen", body).g > 1.0F, flash.a > 0.0F);
        EXPECT_TRUE(near(vec3f{is.at("seen", body)}, vec3f{should.at("seen", body)}, 0.02F * std::max(1.0F, should.at("seen", body).g)));
        return wrong(is, should, "seen", 0.1F);
    };
    const f32 without = after(Color::WHITE.withA(0.0F));  // Smooth edges
    EXPECT_LT(after(Color::WHITE), without + 2.0F) << without;
    EXPECT_LT(after(Color::WHITE.withA(0.0F)), without + 2.0F) << without;
}

TEST_F(SceneTaaTest, AnySizeAndTimeIsFine) {
    addBoxes(4, 20);
    indirect("ULTRA");
    for (const vec2u size : {vec2u{64, 64}, vec2u{161, 91}, vec2u{1, 1}, vec2u{336, 144}}) {
        for (const f64 steps : {1.0, 0.0, -5.0, 1e6}) {
            const auto shot = next(size, 0.5F, steps);
            EXPECT_TRUE(std::ranges::all_of(shot.images.at("seen"), [](vec4f pixel) { return std::isfinite(pixel.r + pixel.g + pixel.b + pixel.a); }));
        }
    }
    scene_.models.clear();
    std::ignore = next({64, 64});
}

// Outlines and warnings are drawn over the finished picture, where nothing calms them any more. So they need a depth that does not shake.
TEST_F(SceneTaaTest, ThereIsADepthThatDoesNotShake) {
    constexpr vec2u SIZE{320, 180};
    addLook({.albedo = {0.6F, 0.6F, 0.6F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({1, 0.5F, 1}, {0.7F, 0.5F, 1}, 0, glm::angleAxis(0.4F, vec3f{0, 0, 1}));
    auto& character =
        scene_.models.emplace_back(SceneModel{.model = model("robot.glb", robot(materialOf(looks_[0]))), .place = cook::Transform{.position = {-3, 0, 0}}});
    character.anim.play(Assets::i().clip("robot.glb#Right"));
    settle();
    const auto should = sharp(SIZE).images.at("depth");
    for (u32 i = 0; i < 4; ++i) {
        const auto shot = next(SIZE);
        const auto& is = shot.images.at("still");
        const auto& shaken = shot.images.at("depth");
        u32 wrong_ones = 0;
        u32 shaken_ones = 0;
        for (usize pixel = 0; pixel < is.size(); ++pixel) {
            wrong_ones += std::abs(is[pixel].r - should[pixel].r) > 1e-4F * should[pixel].r ? 1 : 0;
            shaken_ones += std::abs(shaken[pixel].r - should[pixel].r) > 1e-4F * should[pixel].r ? 1 : 0;
        }
        EXPECT_EQ(wrong_ones, 0U);
        EXPECT_GT(shaken_ones, 100U);
    }
}

// A warning is drawn over the finished picture, so nothing calms it. Not on flat ground, and not around who stands on it.
TEST_F(SceneTaaTest, WarningsDontShake) {
    constexpr vec2u SIZE{320, 180};
    addLook({.albedo = {0.6F, 0.6F, 0.6F}});
    box({0, 0, -1}, {100, 100, 1}, 0, glm::identity<quat>(), true);
    box({1, 0.5F, 1}, {0.7F, 0.5F, 1}, 0, glm::angleAxis(0.4F, vec3f{0, 0, 1}));
    scene_.marks.push_back({.size = {4, 0}, .color = Color{"#ff5a30"}, .is_warning = true});
    for (u32 i = 0; i < 40; ++i) {
        std::ignore = next(SIZE);
    }
    const auto before = next(SIZE);
    for (u32 i = 0; i < 8; ++i) {
        EXPECT_LT(wrong(next(SIZE), before, "picture", 0.06F), 0.1F) << i;
    }
}

// A thing without anything behind it, as in a menu
TEST_F(SceneTaaTest, TheEdgeToNothingIsCalm) {
    constexpr vec2u SIZE{320, 180};
    addLook({.albedo = {0.6F, 0.6F, 0.6F}});
    box({0, 0, 1}, {2, 1.5F, 1}, 0, glm::angleAxis(0.3F, vec3f{0, 0, 1}));
    for (u32 i = 0; i < 40; ++i) {
        std::ignore = next(SIZE);
    }
    const auto before = next(SIZE).images.at("seen");
    EXPECT_GT(std::ranges::count_if(before, [](vec4f pixel) { return pixel.a > 0.1F && pixel.a < 0.9F; }), 100);
    for (u32 i = 0; i < 8; ++i) {
        const auto now = next(SIZE).images.at("seen");
        f32 most = 0.0F;
        for (usize pixel = 0; pixel < now.size(); ++pixel) {
            most = std::max(most, std::abs(now[pixel].a - before[pixel].a));
        }
        EXPECT_LT(most, 0.15F) << i;
    }
}

// On a fast screen, one packet is drawn more than once. All places in a pixel have to count, also then.
TEST_F(SceneTaaTest, NoPlaceInAPixelIsLeftOut) {
    addLook({.albedo = {0.6F, 0.6F, 0.6F}});
    box({0, 0, 1}, {2, 1.5F, 1}, 0);
    Scene::Clock::time_point at{1h};
    const auto shake_of = [&] {
        vec2f ret{};
        drawFrame([&](Graph& g) {
            auto out = renderer_.draw(g, scene_, 1.0F, {64, 64}, time_, at);
            renderer_.drawAir(g, out);
            ret = out.view.shake;
        });
        return ret;
    };
    std::vector<vec2f> places;
    for (u32 i = 0; i < 8; ++i) {
        at += 16ms;
        places.push_back(shake_of());
        EXPECT_EQ(shake_of(), places.back()) << "No time has passed, so this picture does not count.";
    }
    for (const vec2f place : places) {
        EXPECT_EQ(std::ranges::count(places, place), 1);
    }
}

TEST_F(SceneTaaTest, NeedsNoNewMemoryEveryTime) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count.";
    }
    addBoxes(7, 30);
    auto& character = scene_.models.emplace_back(SceneModel{.model = model("robot.glb", robot(R"("name":"Metal")")), .place = cook::Transform{}});
    character.anim.play(Assets::i().clip("robot.glb#Right"));
    settle();
    indirect("MEDIUM");
    u32 needed = 0;
    for (u32 i = 0; i < 10; ++i) {
        time_ += 1.0 / as<f64>(GameClock::STEPS_PER_SECOND);
        drawFrame([&](Graph& g) {
            const u32 before = threadAllocations();
            auto out = renderer_.draw(g, scene_, 1.0F, {128, 72}, time_);
            renderer_.drawAir(g, out);
            needed = threadAllocations() - before;
        });
    }
    EXPECT_EQ(needed, 0U);
}

TEST(Taa, ShakesTheCameraByLessThanAPixel) {
    const Camera camera = gameCamera({3, 4, 0});
    const ViewData view = viewData(camera, {.visible = {320, 180}, .guard = 16});
    vec2f sum{0.0F};
    for (u32 i = 0; i < 8; ++i) {
        const ViewData shaken = Finish::shaken(view, i);
        sum += shaken.shake;
        EXPECT_LE(std::max(std::abs(shaken.shake.x), std::abs(shaken.shake.y)), 0.5F);
        EXPECT_EQ(shaken.still_view_proj, view.view_proj);
        for (const vec3f pos : {vec3f{3, 4, 0}, vec3f{-5, 1, 2}, vec3f{9, 9, 1}}) {
            const vec4f was = view.view_proj * vec4f{pos, 1.0F};
            const vec4f is = shaken.view_proj * vec4f{pos, 1.0F};
            const vec2f way = 0.5F * view.size * ((vec2f{is} / is.w) - (vec2f{was} / was.w));
            EXPECT_LT(glm::distance(way, shaken.shake), 1e-3F);
            const vec4f back = shaken.view_proj_inv * is;
            EXPECT_LT(glm::distance(vec3f{back} / back.w, pos), 1e-2F);
        }
    }
    EXPECT_LT(glm::length(sum / 8.0F), 0.1F) << "The picture would be a little beside its place.";
}
