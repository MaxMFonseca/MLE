#include <cmath>
#include <vector>

#include "FinishTest.h"

namespace {
/// A shot, with its fog
Seen inFog(const Stage& stage, const Shot& shot) {
    DirectLight direct;
    Finish finish;
    return look([&](Graph& g) {
        const auto lit = drawLit(g, direct, stage, shot);
        finish.fog(g, lit.light.lights, lit.gbuffer.depth, lit.light.lit);
        return lit.light.lit;
    });
}

/// How much is left of something, step by step along the way of its light
f64 referenceLeft(const Fog& fog, vec3f eye, vec3f pos) {
    constexpr i32 STEPS = 4'000;
    const f64 way = glm::distance(eye, pos);
    f64 sum = 0.0;
    for (i32 i = 0; i < STEPS; ++i) {
        const f64 part = (i + 0.5) / STEPS;
        const f64 z = std::lerp(as<f64>(pos.z), as<f64>(eye.z), part);
        const f64 mist = fog.density * (z > fog.height ? std::exp((fog.height - z) / fog.fade) : 1.0);
        sum += (mist + ((1.0 - part) * way > fog.clear ? fog.haze : 0.0F)) * way / STEPS;
    }
    return std::exp(-sum);
}
}  // namespace

TEST(Fog, AgreesWithItsFormula) {
    const auto stage = Stage::random(5);
    Shot shot{.day = {.sun_dir = {0.4F, -0.5F, 0.9F}, .sun_color = Color{"#fff0c0"}, .sun_power = 0.8F, .sky_color = Color{"#a0c0ff"}, .sky_power = 0.4F}};
    // Of the light on all sides of a drop. It sends a quarter of the sun to the eye.
    const vec3f around = (0.5F * lightColor(shot.day.sky_color, 0.4F)) + (0.25F * lightColor(shot.day.sun_color, 0.8F));
    const Fog mist{.color = Color{"#80ff80"}, .density = 0.6F, .height = 0.5F, .fade = 0.8F};
    const Fog haze{.haze = 0.2F, .clear = 21.0F};
    const Fog both{.density = 0.2F, .height = -1.0F, .fade = 3.0F, .haze = 0.05F, .clear = 0.0F};
    const Fog above{.density = 0.05F, .height = 40.0F};  // The eye is in it too.
    for (const auto& ci : SIZES) {
        for (const auto& fog : {mist, haze, both, above}) {
            shot.view = ci;
            const auto without = inFog(stage, shot);
            shot.view.fog = fog;
            const auto with = inFog(stage, shot);
            u32 edges = 0;
            for (u32 i = 0; i < with.pixels.size(); i += 97) {
                const vec2f pixel = vec2f{i % with.size.x, i / with.size.x} + 0.5F - as<f32>(ci.guard);  // NOLINT(bugprone-integer-division)
                const auto hit = stage.trace(shot.camera.ray(pixel, vec2f{ci.visible}));
                const auto left = as<f32>(referenceLeft(fog, shot.camera.pos, hit.pos));
                const vec3f expected = glm::mix(around * vec3f{fog.color.toLinear()}, vec3f{without.pixels[i]}, left);
                edges += glm::distance(vec3f{with.pixels[i]}, expected) > 0.004F + (0.01F * glm::length(expected)) ? 1 : 0;
                ASSERT_EQ(with.pixels[i].a, 1.0F);
            }
            EXPECT_LT(edges, with.pixels.size() / 97 / 40);
        }
    }
}

// Along the ground, where the height does not change, and from below
TEST(Fog, LevelWaysAreRight) {
    Stage stage;
    stage.box({0.0F, 21.0F, 0.0F}, {50.0F, 1.0F, 50.0F}, {.albedo = vec3f{0.0F}, .emission = vec3f{1.0F}});
    for (const f32 z : {0.0F, 0.0005F, -3.0F, 2.0F}) {
        const Fog fog{.density = 0.07F, .height = 0.5F, .fade = 2.0F};
        const Shot shot{.camera = Camera::lookAt({0.0F, 0.0F, 1.0F}, {0.0F, 20.0F, 1.0F + z}),
                        .view = {.visible = {33, 33}, .fog = fog},
                        .day = {.sun_power = 0.0F, .sky_power = 0.0F}};
        EXPECT_NEAR(inFog(stage, shot).at({16, 16}).x, referenceLeft(fog, shot.camera.pos, {0.0F, 20.0F, 1.0F + z}), 0.003F) << z;
    }
}

// The same everywhere is what a very large number for `fade` says, or one without an end.
TEST(Fog, CanBeAsDenseEverywhere) {
    Stage stage;
    stage.box({0.0F, 21.0F, 0.0F}, {50.0F, 1.0F, 50.0F}, {.albedo = vec3f{0.0F}, .emission = vec3f{1.0F}});
    for (const f32 fade : {1e4F, 1e6F, inf<f32>()}) {
        for (const f32 z : {0.0F, 0.02F, 1.5F}) {
            const Fog fog{.density = 0.05F, .fade = fade};
            const Shot shot{.camera = Camera::lookAt({0.0F, 0.0F, 1.5F}, {0.0F, 20.0F, 1.5F + z}),
                            .view = {.visible = {33, 33}, .fog = fog},
                            .day = {.sun_power = 0.0F, .sky_power = 0.0F}};
            EXPECT_NEAR(inFog(stage, shot).at({16, 16}).x, std::exp(-0.05F * std::sqrt(400.0F + (z * z))), 0.003F) << fade << " " << z;
        }
    }
}

// One wrong number switches off what it is for, and nothing else.
TEST(Fog, ImpossibleNumbersAreNoFog) {
    Stage stage;
    stage.box({0.0F, 21.0F, 0.0F}, {50.0F, 1.0F, 50.0F}, {.albedo = vec3f{0.0F}, .emission = vec3f{1.0F}});
    const f32 no = nan<f32>();
    const f32 all = inf<f32>();
    const auto left = [&](Fog fog) {
        fog.haze = fog.haze == 0.0F ? 0.05F : fog.haze;
        const Shot shot{.camera = Camera::lookAt({0.0F, 0.0F, 1.0F}, {0.0F, 20.0F, 1.0F}),
                        .view = {.visible = {33, 33}, .fog = fog},
                        .day = {.sun_power = 0.0F, .sky_power = 0.0F}};
        return inFog(stage, shot).at({16, 16}).x;
    };
    const f32 haze = std::exp(-1.0F);
    EXPECT_NEAR(left({.height = no}), haze, 0.003F);
    EXPECT_NEAR(left({.density = 1.0F, .height = no}), haze, 0.003F);
    EXPECT_NEAR(left({.density = 1.0F, .height = -all}), haze, 0.003F);
    EXPECT_NEAR(left({.density = no}), haze, 0.003F);
    EXPECT_NEAR(left({.edge = {.center = {no, 0.0F}, .size = {5.0F, 5.0F}, .width = 1.0F}}), haze, 0.003F);
    EXPECT_NEAR(left({.edge = {.center = {0.0F, all}, .size = {5.0F, 5.0F}, .width = 1.0F}}), haze, 0.003F);
    EXPECT_NEAR(left({.edge = {.size = {all, all}, .width = 1.0F}}), haze, 0.003F) << "the edge is nowhere";
    EXPECT_NEAR(left({.edge = {.size = {no, 30.0F}, .width = 1.0F}}), haze, 0.003F);
    EXPECT_NEAR(left({.edge = {.size = {30.0F, -1.0F}, .width = 1.0F}}), haze, 0.003F);
    EXPECT_EQ(left({.density = all, .height = 5.0F}), 0.0F) << "so dense that nothing is left";
    EXPECT_EQ(left({.haze = all}), 0.0F);
}

// Rectangles with round corners, up to a circle
TEST(Fog, NobodySeesTheEndOfTheMap) {
    Stage stage;
    stage.ground({.albedo = vec3f{0.0F}, .emission = vec3f{1.0F}});
    const auto left = [&](const Fog::Edge& edge, vec2f at) {
        const Shot shot{.camera = gameCamera({at, 0.0F}), .view = {.visible = {33, 33}, .fog = {.edge = edge}}, .day = {.sun_power = 0.0F, .sky_power = 0.0F}};
        return inFog(stage, shot).at({16, 16}).x;
    };
    const Fog::Edge room{.center = {5.0F, 3.0F}, .size = {20.0F, 10.0F}, .radius = 4.0F, .width = 3.0F};
    EXPECT_NEAR(left(room, {5.0F, 3.0F}), 1.0F, 0.001F) << "in the middle";
    EXPECT_NEAR(left(room, {21.8F, 3.0F}), 1.0F, 0.01F) << "just where it begins";
    EXPECT_NEAR(left(room, {23.5F, 3.0F}), 0.5F, 0.02F) << "half of the way";
    EXPECT_NEAR(left(room, {5.0F, -5.5F}), 0.5F, 0.02F);
    EXPECT_NEAR(left(room, {25.1F, 3.0F}), 0.0F, 0.001F);
    EXPECT_NEAR(left(room, {60.0F, 3.0F}), 0.0F, 0.001F);
    // The corner has its center 4 units inside of both sides.
    const vec2f corner{21.0F, 9.0F};
    const vec2f diagonal{std::sqrt(0.5F)};
    EXPECT_NEAR(left(room, corner + (2.5F * diagonal)), 0.5F, 0.02F);
    EXPECT_NEAR(left(room, corner + (4.1F * diagonal)), 0.0F, 0.001F);
    const Fog::Edge circle{.size = {15.0F, 15.0F}, .radius = 15.0F, .width = 2.0F};
    for (const f32 angle : {0.0F, 1.0F, 2.5F, 5.0F}) {
        EXPECT_NEAR(left(circle, 14.0F * vec2f{std::cos(angle), std::sin(angle)}), 0.5F, 0.02F) << angle;
    }
}

// Water and smoke are drawn after the fog and do it by themselves. They have to look like opaque things in the same place.
TEST(Fog, WhatCanBeSeenThroughGetsTheSameLightAndFog) {
    const auto stage = Stage::random(8);
    const Shot shot{.view = {.visible = {120, 70}, .guard = 9, .fog = {.density = 0.3F, .height = 0.2F, .fade = 1.0F}},
                    .day = {.sun_dir = {0.4F, -0.5F, 0.9F}, .sun_power = 0.8F, .ground_color = Color::RED, .ground_power = 0.2F},
                    .lamps = {{.pos = {2.0F, 1.0F, 2.5F}, .color = Color::GREEN, .power = 2.0F}},
                    .shadow = true,
                    .heights = {0.0F, 4.0F}};
    const auto opaque = inFog(stage, shot);
    const auto glass = Pipelines::i().add<ShapesPC>(GraphicsCI{
        .name = "Shapes.Glass",
        .vert = "mle/shaders/fullscreen.vert",
        .frag = "shaders/shapes_glass.frag",
        .colors = {DirectLight::LIT},
        .depth = GBuffer::DEPTH,
        .depth_write = false,
    });
    DirectLight direct;
    Stage ground;
    ground.ground();
    const auto seen = look([&](Graph& g) {
        const auto lit = drawLit(g, direct, ground, shot);
        const auto shadow = stage.cast(g, lit.view, {.sun_dir = shot.day.sun_dir, .heights = shot.heights});
        const auto light = direct.draw(g, {.gbuffer = lit.gbuffer, .view = lit.view, .day = shot.day, .lamps = shot.lamps, .shadow = shadow});
        auto pass = g.graphics("Glass").depthRead(lit.gbuffer.depth).color(light.lit, Keep{});
        light.lights.sample(pass);
        pass.run([=, &stage, lights = light.lights](Pass& p) { stage.draw(p, glass, lights.view(p)); });
        return light.lit;
    });
    u32 different = 0;
    for (usize i = 0; i < seen.pixels.size(); ++i) {
        different += glm::distance(seen.pixels[i], opaque.pixels[i]) > 0.003F + (0.03F * glm::length(opaque.pixels[i])) ? 1 : 0;
    }
    // The G-buffer rounds colors and normals a little.
    EXPECT_LT(different, seen.pixels.size() / 50);
}

TEST(Fog, ItIsDarkInTheNightAndHidesTheHorizon) {
    Stage stage;
    stage.ball({0.0F, 0.0F, 0.0F}, vec3f{1.0F});
    Shot shot{.view = {.visible = {64, 64}, .fog = {.haze = 1.0F}}, .day = {.sun_power = 0.0F, .sky_power = 0.5F}};
    const auto day = inFog(stage, shot);
    EXPECT_NEAR(day.at({2, 2}).x, 0.25F, 0.001F) << "where nobody has drawn anything";
    EXPECT_EQ(day.at({2, 2}).a, 1.0F);
    shot.day.sky_power = 0.0F;
    EXPECT_EQ(inFog(stage, shot).at({2, 2}).x, 0.0F);
}
