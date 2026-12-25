#include <algorithm>
#include <cmath>
#include <vector>

#include "FinishTest.h"
#include "mle/utils/RNG.h"

namespace {
constexpr f32 STEP = 1.0F / 255.0F;

vec3f toSrgb(vec3f light) {
    return vec3f{Color{glm::clamp(light, 0.0F, 1.0F)}.toSRGB()};
}
void expectClose(vec3f got, vec3f expected, f32 steps, const std::string& what) {
    for (i32 i = 0; i < 3; ++i) {
        EXPECT_NEAR(got[i], expected[i], steps * STEP) << "channel " << i << " " << what;
    }
}

/// Every pixel has light of its own: all brightnesses from 0.0001 to 1,000 in all colors
std::vector<vec4f> anyLight(vec2u size) {
    RNG rng{12};
    std::vector<vec4f> ret;
    ret.reserve(usize{size.x} * size.y);
    for (u32 i = 0; i < size.x * size.y; ++i) {
        ret.emplace_back(vec3f{rng.rngf(), rng.rngf(), rng.rngf()} * std::exp2(rng.rngf(-13.3F, 10.0F)), 1.0F);
    }
    return ret;
}

/// What a grading does, step by step, with sRGB numbers
vec3f referenceGrading(const Grading& grading, vec3f color) {
    const auto linear = [](vec3f c) { return vec3f{Color{c}.toLinear()}; };
    const auto brightness = [](vec3f c) { return (0.2126F * c.r) + (0.7152F * c.g) + (0.0722F * c.b); };
    vec3f warm{std::pow(2.0F, 0.5F * grading.temperature), 1.0F, std::pow(2.0F, -0.8F * grading.temperature)};
    warm /= brightness(warm);
    color = toSrgb(linear(color) * warm);
    for (i32 i = 0; i < 3; ++i) {
        constexpr f32 GREY = 118.0F / 255.0F;
        const f32 end = color[i] < GREY ? 0.0F : 1.0F;
        color[i] = end + ((GREY - end) * std::pow((color[i] - end) / (GREY - end), grading.contrast));
    }
    vec3f light = linear(color);
    const f32 grey = brightness(light);
    light = glm::max(grey + ((light - grey) * grading.saturation), 0.0F);
    const f32 bright = toSrgb(vec3f{grey}).x;
    light *= glm::mix(vec3f{1.0F}, linear(vec3f{grading.shadows}), std::pow(1.0F - bright, 2.0F));
    light *= glm::mix(vec3f{1.0F}, linear(vec3f{grading.lights}), bright * bright);
    return toSrgb(light);
}
}  // namespace

// The whole way: a texture with middle grey on flat ground in white light, and the pixel that somebody sees.
TEST(Develop, MiddleGreyStaysMiddleGrey) {
    for (const f32 grey : {0.18F, 0.5F, 0.02F}) {
        Stage stage;
        stage.ground({.albedo = vec3f{grey}});
        const Shot shot{.day = {.sun_power = 0.0F, .sky_power = 1.0F}};
        DirectLight direct;
        Finish finish;
        const auto seen = look([&](Graph& g) {
            const auto lit = drawLit(g, direct, stage, shot);
            return finish.upscale(g, finish.antialias(g, finish.develop(g, lit.view, lit.light.lit)), {200, 120});
        });
        // A texture has 8 bits too, so it can be one step off.
        expectClose(vec3f{seen.at(seen.size / 2U)}, toSrgb(vec3f{grey}), 1.6F, fmt::format("of {}", grey));
    }
}

TEST(Develop, TheToneCurveIsRightForAllLight) {
    const vec2u size{64, 48};
    const auto light = anyLight(size);
    const auto from = fromLight(size, [&](vec2u p) { return light[(p.y * size.x) + p.x]; });
    for (const f32 exposure : {1.0F, 0.25F, 3.0F}) {
        Finish finish;
        const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView(size, 0, exposure), lit, PLAIN); });
        for (usize i = 0; i < light.size(); ++i) {
            expectClose(vec3f{seen.pixels[i]}, toSrgb(referenceCurve(vec3f{light[i]} * exposure)), 1.5F, fmt::format("of {}", light[i]));
            ASSERT_FALSE(HasFailure());
        }
    }
}

// Something that gets brighter must never look darker, and colors must not turn into others on the way to white.
TEST(Develop, AGreyRampAndFireStaySmooth) {
    const vec2u size{512, 2};
    const auto power = [](u32 x) { return std::exp2((as<f32>(x) / 32.0F) - 8.0F); };  // Up to 256
    const vec3f fire = lightColor(Color{"#ff8020"}, 1.0F);
    const auto from = fromLight(size, [&](vec2u p) { return vec4f{power(p.x) * (p.y == 0 ? vec3f{1.0F} : fire), 1.0F}; });
    Finish finish;
    const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.antialias(g, finish.develop(g, flatView(size), lit, PLAIN)); });
    for (u32 x = 1; x < size.x; ++x) {
        const auto grey = seen.at({x, 0});
        EXPECT_NEAR(grey.r, grey.b, 1.1F * STEP) << x;
        EXPECT_GE(grey.r, seen.at({x - 1, 0}).r - (1.1F * STEP)) << x;
        const auto now = seen.at({x, 1});
        EXPECT_GE(now.r, seen.at({x - 1, 1}).r - (1.1F * STEP)) << x;
        EXPECT_GE(now.r + STEP, now.g);
        EXPECT_GE(now.g + STEP, now.b) << "fire is never pink or yellow";
    }
    EXPECT_GT(seen.at({size.x - 1, 0}).r, 0.99F);
    // At four times the white of a card, it is still clearly orange.
    EXPECT_LT(seen.at({320, 1}).b, 0.62F * seen.at({320, 1}).r);
}

// The dither must not put dots on black, on no card.
TEST(Develop, WhatFitsInto8BitsStays) {
    for (const f32 value : {0.0F, 1.0F, 5.0F, 60.0F, 180.0F}) {
        const vec3f light{Color{vec3f{value * STEP}}.toLinear()};
        const auto from = fromLight({64, 64}, [&](vec2u) { return vec4f{light, 1.0F}; });
        Finish finish;
        const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView({64, 64}), lit, PLAIN); });
        for (const auto& pixel : seen.pixels) {
            ASSERT_NEAR(pixel.r, value * STEP, 0.1F * STEP);
        }
    }
}

// Between two steps of the 8 bits, the average of some pixels is right, or the sky would have stripes.
TEST(Develop, SlowChangesHaveNoStripes) {
    for (const f32 value : {0.3F, 10.25F, 117.5F, 200.7F}) {
        const vec3f light{Color{vec3f{value * STEP}}.toLinear()};
        const auto from = fromLight({32, 32}, [&](vec2u) { return vec4f{light, 1.0F}; });
        Finish finish;
        const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView({32, 32}), lit, PLAIN); });
        f32 sum = 0.0F;
        for (const auto& pixel : seen.pixels) {
            sum += pixel.r / STEP / as<f32>(seen.pixels.size());
        }
        EXPECT_NEAR(sum, value, 0.08F);
    }
}

TEST(Develop, GradingDoesWhatItsNumbersSay) {
    const vec2u size{64, 48};
    RNG rng{4};
    std::vector<vec4f> colors;
    colors.reserve(usize{size.x} * size.y);
    for (u32 i = 0; i < size.x * size.y; ++i) {
        colors.emplace_back(rng.rngf(), rng.rngf(), rng.rngf(), 1.0F);
    }
    // Below the bend of the tone curve, so only the grading changes them.
    const auto from = fromLight(size, [&](vec2u p) { return vec4f{0.76F * vec3f{Color{colors[(p.y * size.x) + p.x]}.toLinear()}, 1.0F}; });
    const Grading night{.bloom = 0.0F, .temperature = -0.7F, .contrast = 1.3F, .saturation = 0.6F, .shadows = Color{"#6080ff"}, .lights = Color{"#fff0c0"}};
    const Grading fire{.bloom = 0.0F, .temperature = 0.9F, .contrast = 0.8F, .saturation = 1.4F};
    Finish finish;
    for (const auto& grading : {night, Grading::mix(night, fire, 0.5F), fire, Grading{.bloom = 0.0F, .saturation = 0.0F}}) {
        const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView(size), lit, grading); });
        f32 worst = 0.0F;
        f64 sum = 0.0;
        for (usize i = 0; i < colors.size(); ++i) {
            const vec3f before = toSrgb(0.76F * vec3f{Color{colors[i]}.toLinear()});
            const vec3f off = glm::abs(vec3f{seen.pixels[i]} - referenceGrading(grading, before)) / STEP;
            worst = std::max({worst, off.r, off.g, off.b});
            sum += off.r + off.g + off.b;
        }
        // Between the 32 steps of the table, a channel that gets to 0 stops there a little more softly.
        EXPECT_LT(worst, 15.0F);
        EXPECT_LT(sum / as<f64>(3 * colors.size()), 0.5);
    }
}

TEST(Develop, AGradingGoesFromOneToTheNext) {
    const Grading a{.bloom = 0.0F, .temperature = -1.0F, .shadows = Color::BLACK, .vignette = 0.2F};
    const Grading b{.bloom = 0.1F, .temperature = 1.0F, .shadows = Color::WHITE, .vignette = 0.6F};
    const auto same = [](const Grading& x, const Grading& y) {
        return x.bloom == y.bloom && x.temperature == y.temperature && x.shadows == y.shadows && x.vignette == y.vignette;
    };
    EXPECT_TRUE(same(Grading::mix(a, b, 0.0F), a));
    EXPECT_TRUE(same(Grading::mix(a, b, 1.0F), b));
    const auto half = Grading::mix(a, b, 0.5F);
    EXPECT_FLOAT_EQ(half.bloom, 0.05F);
    EXPECT_FLOAT_EQ(half.temperature, 0.0F);
    EXPECT_FLOAT_EQ(half.shadows.g, 0.5F);
    EXPECT_FLOAT_EQ(half.vignette, 0.4F);
}

// Also two of them in one frame
TEST(Develop, EveryPictureHasItsOwnGrading) {
    const auto from = fromLight({8, 8}, [](vec2u) { return vec4f{0.3F, 0.1F, 0.1F, 1.0F}; });
    Finish finish;
    GraphCache cache;
    const Grading grey{.bloom = 0.0F, .saturation = 0.0F};
    const Grading red{.bloom = 0.0F, .saturation = 2.0F};
    const auto frame = [&](const Grading& first, const Grading& second) {
        Pixels a;
        Pixels b;
        const auto point = runGraph(cache, [&](Graph& g) {
            const auto lit = g.import(*from);
            a = {g, finish.develop(g, flatView({8, 8}), lit, first)};
            b = {g, finish.develop(g, flatView({8, 8}), lit, second)};
        });
        return std::pair{a.read(point).front(), b.read(point).front()};
    };
    for (u32 i = 0; i < 3; ++i) {
        const auto [a, b] = frame(grey, red);
        EXPECT_NEAR(a.r, a.g, 1.1F * STEP) << i;
        EXPECT_GT(b.r, b.g + 0.3F) << i;
    }
    const auto passes = [&] { return cache.plan_.steps.size(); };
    (void)frame(red, red);
    const auto before = passes();
    (void)frame(red, Grading{.bloom = 0.0F});
    EXPECT_EQ(passes(), before - 1) << "a neutral one needs no table";
}

TEST(Develop, TheVignetteIsForTheVisiblePart) {
    const vec2u visible{60, 40};
    const auto from = fromLight(visible + 20U, [](vec2u) { return vec4f{vec3f{0.5F}, 1.0F}; });
    Finish finish;
    const auto seen =
        look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView(visible, 10), lit, {.bloom = 0.0F, .vignette = 0.6F}); });
    ASSERT_EQ(seen.size, visible);
    EXPECT_NEAR(seen.light({30, 20}).x, 0.5F, 0.005F);
    // In the middle of the pixel, which is not quite at the side
    const auto dark = [&](vec2f pixel) {
        return 1.0F - (0.3F * glm::dot((pixel + 0.5F) / vec2f{visible} * 2.0F - 1.0F, (pixel + 0.5F) / vec2f{visible} * 2.0F - 1.0F));
    };
    for (const vec2u corner : {vec2u{0, 0}, vec2u{59, 0}, vec2u{0, 39}, vec2u{59, 39}}) {
        EXPECT_NEAR(seen.light(corner).x, 0.5F * dark(corner), 0.005F);
    }
    EXPECT_NEAR(seen.light({0, 20}).x, 0.5F * dark({0.0F, 20.0F}), 0.006F) << "half as much in the middle of a side";
}

// The visible part begins behind the guard band.
TEST(Develop, TheGuardBandIsCutOff) {
    const vec2u visible{33, 21};
    const u32 guard = 7;
    const auto from = fromLight(visible + (2U * guard), [](vec2u p) { return vec4f{as<f32>(p.x) / 64.0F, as<f32>(p.y) / 64.0F, 0.0F, 1.0F}; });
    Finish finish;
    const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView(visible, guard), lit, PLAIN); });
    ASSERT_EQ(seen.size, visible);
    for (const vec2u p : {vec2u{0, 0}, vec2u{32, 20}, vec2u{5, 17}}) {
        expectClose(vec3f{seen.at(p)}, toSrgb({as<f32>(p.x + guard) / 64.0F, as<f32>(p.y + guard) / 64.0F, 0.0F}), 1.5F, fmt::format("at {}", p));
    }
}

TEST(Develop, WhereNothingIsThePictureIsTransparent) {
    const auto from = fromLight({32, 32}, [](vec2u p) { return p.x < 16 ? vec4f{0.0F} : vec4f{vec3f{0.4F}, 1.0F}; });
    Finish finish;
    const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.antialias(g, finish.develop(g, flatView({32, 32}), lit, PLAIN)); });
    EXPECT_EQ(seen.at({3, 3}), vec4f{0.0F});
    EXPECT_EQ(seen.at({30, 3}).w, 1.0F);
}

// Water or smoke of a game can draw anything into the light.
TEST(Develop, OneBrokenPixelStaysAlone) {
    const f32 no = nan<f32>();
    const f32 all = inf<f32>();
    for (const vec4f broken : {vec4f{no, no, no, 1.0F}, vec4f{-all, no, -5.0F, 1.0F}, vec4f{no, 0.2F, no, no}, vec4f{all, all, all, 1.0F}}) {
        const auto from = fromLight({64, 64}, [&](vec2u p) { return p == vec2u{31, 30} ? broken : vec4f{vec3f{0.2F}, 1.0F}; });
        Finish finish;
        const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) {
            const auto picture = finish.develop(g, flatView({64, 64}), lit, {.bloom = 0.5F, .contrast = 1.2F});
            return finish.blur(g, finish.upscale(g, finish.antialias(g, picture), {80, 80}), 2.0F);
        });
        for (u32 i = 0; i < seen.pixels.size(); ++i) {
            // Endless light is a white spot.
            const f32 allowed =
                broken.r == all ? 6.0F / std::max(glm::distance(vec2f{i % 80, i / 80}, vec2f{39.0F, 38.0F}), 1.0F) : 0.2F;  // NOLINT(bugprone-integer-division)
            ASSERT_NEAR(seen.pixels[i].r, seen.at({0, 0}).r, std::min(allowed, 0.55F));
        }
        EXPECT_NEAR(seen.at({0, 0}).r, toSrgb(vec3f{0.2F}).r, 0.03F);
    }
    // Numbers of a game too
    const auto from = fromLight({16, 16}, [](vec2u) { return vec4f{vec3f{0.2F}, 1.0F}; });
    Finish finish;
    const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) {
        return finish.develop(
            g, flatView({16, 16}, 0, no), lit,
            {.bloom = no, .temperature = no, .contrast = no, .saturation = no, .shadows = Color{no, no, no}, .lights = Color{1.0F, all, no}, .vignette = no});
    });
    expectClose(vec3f{seen.at({8, 8})}, toSrgb(vec3f{0.2F}), 1.5F, "with numbers that are none");
    const auto black = look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView({16, 16}, 0, 0.0F), lit); });
    EXPECT_EQ(black.at({8, 8}), (vec4f{0.0F, 0.0F, 0.0F, 1.0F})) << "without any exposure";
}
