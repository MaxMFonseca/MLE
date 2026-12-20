#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

#include "../finish/FinishTest.h"
#include "mle/lighting/FogLight.h"

namespace {
/// Only the fog of a shot: nothing else has any light.
Seen fogOf(const Stage& stage, const Shot& shot, f32 time = 0.0F) {
    DirectLight direct;
    Finish finish;
    FogLight fog;
    return look([&](Graph& g) {
        auto lit = drawLit(g, direct, stage, shot);
        if (const auto air = fog.draw(g, {.lights = lit.light.lights, .time = time})) {
            lit.light.lights.setAir(*air);
        }
        finish.fog(g, lit.light.lights, lit.gbuffer.depth, lit.light.lit);
        return lit.light.lit;
    });
}
constexpr Look DARK{.albedo = vec3f{0.0F}};

Shot night(const Fog& fog, std::vector<Lamp> lamps) {
    return {.view = {.visible = {320, 180}, .fog = fog}, .day = {.sun_power = 0.0F, .sky_power = 0.0F}, .lamps = std::move(lamps)};
}
/// Between the pixels too
vec4f colorAt(const Seen& seen, const Shot& shot, vec3f pos) {
    const vec2f at = shot.camera.project(pos, vec2f{shot.view.visible}).value_or(vec2f{0.0F}) + as<f32>(shot.view.guard) - 0.5F;
    const vec2f low = glm::floor(at);
    const vec2f part = at - low;
    const vec2u p{glm::clamp(low, vec2f{0.0F}, vec2f{seen.size} - 2.0F)};
    return glm::mix(glm::mix(seen.at(p), seen.at(p + vec2u{1, 0}), part.x), glm::mix(seen.at(p + vec2u{0, 1}), seen.at(p + 1U), part.x), part.y);
}
/// What the fog sends to the eye from one lamp without shadows, step by step
f32 reference(const Fog& fog, const Lamp& lamp, vec3f eye, vec3f pos) {
    constexpr i32 STEPS = 20'000;
    const f64 way = glm::distance(eye, pos);
    f64 left = 1.0;
    f64 sum = 0.0;
    for (i32 i = 0; i < STEPS; ++i) {
        const vec3f at = glm::mix(eye, pos, as<f32>((i + 0.5) / STEPS));
        const f64 mist = fog.density * (at.z > fog.height ? std::exp((fog.height - at.z) / fog.fade) : 1.0F);
        const f64 hidden = 1.0 - std::exp(-(mist + (as<f64>(glm::distance(eye, at)) > fog.clear ? fog.haze : 0.0F)) * way / STEPS);
        const f64 distance2 = glm::dot(at - lamp.pos, at - lamp.pos);
        const f64 fades = std::max(1.0 - std::pow(distance2 / (lamp.reach * lamp.reach), 2.0), 0.0);
        sum += left * hidden * 0.25 * lamp.power * fades * fades / std::max(distance2, 0.01);
        left *= 1.0 - hidden;
    }
    return as<f32>(sum);
}
}  // namespace

TEST(FogLight, LampsShineInItAsMuchAsTheyShould) {
    Stage stage;
    stage.ground(DARK);
    const Lamp lamp{.pos = {0.0F, 0.0F, 1.5F}, .power = 4.0F, .reach = 12.0F};
    for (const Fog& fog :
         {Fog{.density = 0.3F, .height = 0.8F, .fade = 0.6F}, Fog{.haze = 0.06F}, Fog{.density = 0.5F, .height = 0.2F, .fade = 0.4F, .haze = 0.02F}}) {
        const auto shot = night(fog, {lamp});
        const auto seen = fogOf(stage, shot);
        for (const vec3f pos :
             {vec3f{1.8F, 0.4F, 0.0F}, vec3f{-3.0F, 1.0F, 0.0F}, vec3f{0.3F, -4.0F, 0.0F}, vec3f{6.0F, 3.0F, 0.0F}, vec3f{-9.0F, -3.0F, 0.0F}}) {
            const f32 expected = reference(fog, lamp, shot.camera.pos, pos);
            EXPECT_NEAR(colorAt(seen, shot, pos).g, expected, (0.1F * expected) + 2e-4F) << fmt::format("{} density {} haze {}", pos, fog.density, fog.haze);
        }
    }
}

TEST(FogLight, WhatIsInTheWayMakesItDark) {
    Stage stage;
    stage.ground(DARK);
    stage.box({2.0F, 0.0F, 1.5F}, {0.2F, 3.0F, 1.5F}, DARK);
    auto shot = night({.density = 0.4F, .height = 1.0F, .fade = 0.5F}, {{.pos = {0.0F, 0.0F, 1.0F}, .power = 4.0F, .reach = 15.0F, .shadow = true}});
    const auto open = fogOf(stage, shot);
    LampShadows shadows;
    shot.lamp_shadows = &shadows;
    const auto seen = fogOf(stage, shot);
    const auto left = [&](vec3f pos) { return colorAt(seen, shot, pos).g / colorAt(open, shot, pos).g; };
    EXPECT_NEAR(left({-3.0F, 0.0F, 0.0F}), 1.0F, 0.05F);
    EXPECT_NEAR(left({0.8F, -1.0F, 0.0F}), 1.0F, 0.05F);
    EXPECT_LT(left({4.0F, 0.0F, 0.0F}), 0.05F);
    EXPECT_LT(left({6.0F, 1.0F, 0.0F}), 0.05F);

    // The same for the sun, which comes from the left here
    Shot day{.view = shot.view, .day = {.sun_dir = {-1.0F, 0.0F, 1.0F}, .sun_power = 1.0F, .sky_power = 0.0F}, .shadow = true, .heights = {0.0F, 3.0F}};
    const auto lit = fogOf(stage, day);
    EXPECT_LT(colorAt(lit, day, {2.7F, 0.0F, 0.0F}).g, 0.15F * colorAt(lit, day, {-3.0F, 0.0F, 0.0F}).g);
    EXPECT_NEAR(colorAt(lit, day, {2.7F, 5.0F, 0.0F}).g, colorAt(lit, day, {-3.0F, 5.0F, 0.0F}).g, 0.01F);
}

// The camera moves by parts of a pixel and by whole meters. What a place in the world looks like must not change, or the fog flickers.
TEST(FogLight, NothingFlickersWhenTheCameraMoves) {
    Stage stage;
    stage.ground(DARK);
    for (i32 i = 0; i < 9; ++i) {
        stage.box({-8.0F + (2.0F * as<f32>(i)), 1.0F, 1.0F}, {0.2F, 0.2F, 1.0F}, DARK);
    }
    auto shot =
        night({.density = 0.5F, .height = 0.6F, .fade = 0.4F, .haze = 0.01F}, {{.pos = {0.4F, 3.0F, 0.9F}, .power = 5.0F, .reach = 14.0F, .shadow = true},
                                                                               {.pos = {-5.0F, -1.0F, 0.7F}, .power = 3.0F, .reach = 14.0F, .shadow = true}});
    shot.day = {.sun_dir = {0.6F, 0.8F, 1.0F}, .sun_power = 0.3F, .sky_power = 0.0F};
    shot.shadow = true;
    shot.view.visible = {640, 360};  // From here on the volume has as many places as in large pictures.
    LampShadows shadows;
    shot.lamp_shadows = &shadows;
    std::array<vec3f, 400> places{};
    for (u32 i = 0; i < places.size(); ++i) {
        const vec2u place{i % 25, i / 25};
        places.at(i) = vec3f{(vec2f{place} * vec2f{0.41F, 0.43F}) - vec2f{5.0F, 4.0F}, 0.0F};
    }
    // Also a little around it
    const auto is_hidden = [&](vec3f place) {
        return std::ranges::any_of(std::array{vec2f{-0.2F, 0.0F}, vec2f{0.2F, 0.0F}, vec2f{0.0F, -0.2F}, vec2f{0.0F, 0.2F}}, [&](vec2f beside) {
            const vec3f to = place + vec3f{beside, 0.0F};
            return glm::distance(stage.trace({shot.camera.pos, glm::normalize(to - shot.camera.pos)}).pos, to) > 0.01F;
        });
    };
    // What changes evenly is right: the eye looks through other fog to the same place. A jump is what is not halfway between the pictures around it.
    std::array<std::vector<f32>, 2> before;
    f32 worst = 0.0F;
    f64 sum = 0.0;
    u32 count = 0;
    // Over a meter in all, so the grid of cells follows several times
    for (i32 step = 0; step < 30; ++step) {
        const f32 way = 0.037F * as<f32>(step);
        shot.camera = gameCamera({way, -0.6F * way, 0.0F});
        const auto seen = fogOf(stage, shot);
        std::vector<f32> now;
        std::ranges::transform(places, std::back_inserter(now), [&](vec3f place) { return is_hidden(place) ? -1.0F : colorAt(seen, shot, place).g; });
        for (usize i = 0; i < before[0].size(); ++i) {
            if (std::min({now[i], before[0][i], before[1][i]}) >= 0.0F) {
                const f32 change = std::abs(before[1][i] - (0.5F * (now[i] + before[0][i]))) / (before[1][i] + 0.005F);
                worst = std::max(worst, change);
                sum += change;
                ++count;
            }
        }
        before[0] = std::exchange(before[1], std::move(now));
    }
    EXPECT_GT(count, 8'000U);
    EXPECT_LT(sum / count, 0.001);
    EXPECT_LT(worst, 0.02F);
}

// Neighbours differ about as much as the ones before them did: there are no edges, blocks or stripes in it.
TEST(FogLight, NobodySeesItsCells) {
    Stage stage;
    stage.ground(DARK);
    auto shot = night({.density = 0.5F, .height = 0.6F, .fade = 0.4F}, {{.pos = {0.1F, 0.2F, 0.9F}, .power = 5.0F, .reach = 14.0F}});
    shot.view.visible = {640, 360};
    const auto seen = fogOf(stage, shot);
    f32 worst = 0.0F;
    f32 brightest = 0.0F;
    for (u32 y = 2; y < seen.size.y - 2; ++y) {
        for (u32 x = 2; x < seen.size.x - 2; ++x) {
            const f32 now = seen.at({x, y}).g;
            brightest = std::max(brightest, now);
            for (const vec2u step : {vec2u{1, 0}, vec2u{0, 1}}) {
                const f32 bend = seen.at(vec2u{x, y} + step).g + seen.at(vec2u{x, y} - step).g - (2.0F * now);
                worst = std::max(worst, std::abs(bend) / (now + 0.01F));
            }
        }
    }
    EXPECT_GT(brightest, 0.1F);
    EXPECT_LT(worst, 0.03F);
}

TEST(FogLight, PatchesDriftSlowlyAndHideAsMuchAsBefore) {
    Stage stage;
    stage.ground(DARK);
    Fog fog{.density = 0.5F, .height = 0.6F, .fade = 0.4F};
    Shot shot{.view = {.visible = {320, 180}, .fog = fog}, .day = {.sun_power = 1.0F, .sky_power = 0.0F}};
    const auto average = [](const Seen& seen) {
        f64 sum = 0.0;
        for (const auto& pixel : seen.pixels) {
            sum += pixel.g;
        }
        return sum / as<f64>(seen.pixels.size());
    };
    const auto difference = [](const Seen& a, const Seen& b) {
        f64 sum = 0.0;
        for (usize i = 0; i < a.pixels.size(); ++i) {
            sum += std::abs(a.pixels[i].g - b.pixels[i].g);
        }
        return sum / as<f64>(a.pixels.size());
    };
    const auto flat = fogOf(stage, shot);
    fog.patches = 1.0F;
    fog.wind = {0.5F, 0.2F};
    shot.view.fog = fog;
    const auto patchy = fogOf(stage, shot);
    const f64 much = average(flat);
    EXPECT_GT(much, 0.02);
    EXPECT_NEAR(average(patchy), much, 0.25 * much);
    EXPECT_GT(difference(patchy, flat), 0.2 * much);
    const auto [least, most] = std::ranges::minmax(patchy.pixels | std::views::transform([](const vec4f& pixel) { return pixel.g; }));
    EXPECT_LT(least, 0.35 * much) << "There are places without any.";
    EXPECT_GT(most, 1.4 * much);
    EXPECT_LT(difference(patchy, fogOf(stage, shot, 1.0F / 60.0F)), 0.01 * much);
    EXPECT_GT(difference(patchy, fogOf(stage, shot, 8.0F)), 0.1 * much);
}

TEST(FogLight, ImpossibleNumbersDoNoHarm) {
    Stage stage;
    stage.ground();
    const f32 no = nan<f32>();
    const f32 far = inf<f32>();
    const Lamp lamp{.pos = {0.0F, 0.0F, 1.5F}, .power = 4.0F};
    for (const Fog& fog : {Fog{.density = 0.3F, .patches = no, .patch_size = no, .wind = {no, far}},
                           Fog{.density = 0.3F, .patches = far, .patch_size = 0.0F, .wind = {far, 0.0F}},
                           Fog{.density = far, .height = -far, .fade = 0.0F, .haze = far}, Fog{.density = 0.3F, .height = 1e6F, .fade = 1e6F}}) {
        const auto seen = fogOf(stage, night(fog, {lamp}), 1.0F);
        EXPECT_TRUE(std::ranges::all_of(seen.pixels, [](const vec4f& pixel) { return std::isfinite(pixel.r + pixel.g + pixel.b) && pixel.g >= 0.0F; }));
    }
}

TEST(FogLight, WithoutFogThereIsNothingToDo) {
    Stage stage;
    stage.ground();
    const auto shot = night({.edge = {.size = {5.0F, 5.0F}, .width = 1.0F}}, {{.pos = {0.0F, 0.0F, 1.0F}}});
    DirectLight direct;
    FogLight fog;
    std::ignore = look([&](Graph& g) {
        const auto lit = drawLit(g, direct, stage, shot);
        EXPECT_FALSE(fog.draw(g, {.lights = lit.light.lights}).has_value());
        return lit.light.lit;
    });

    const Setting off{"gfx.fog_light", "0"};
    std::ignore = look([&](Graph& g) {
        const auto lit = drawLit(g, direct, stage, night({.density = 0.3F}, {}));
        EXPECT_FALSE(fog.draw(g, {.lights = lit.light.lights}).has_value());
        return lit.light.lit;
    });
}
