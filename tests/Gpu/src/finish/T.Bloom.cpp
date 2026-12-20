#include <algorithm>
#include <cmath>
#include <vector>

#include "FinishTest.h"
#include "mle/utils/RNG.h"

namespace {
/// All light goes through the bloom, so nothing hides it.
constexpr Grading ONLY_BLOOM{.bloom = 1.0F};

/// A few pixels with this light in a dark picture
Seen glow(vec2u size, const std::vector<std::pair<vec2u, f32>>& lights, const Grading& grading = ONLY_BLOOM, u32 guard = 0) {
    const auto from = fromLight(size + (2U * guard), [&](vec2u p) {
        const auto it = std::ranges::find(lights, p, [](const auto& light) { return light.first; });
        return vec4f{vec3f{it != lights.end() ? it->second : 0.0F}, 1.0F};
    });
    Finish finish;
    return look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView(size, guard), lit, grading); });
}
}  // namespace

TEST(Bloom, TheSumOfLightStaysTheSame) {
    RNG rng{2};
    for (const vec2u size : {vec2u{128, 128}, vec2u{161, 91}, vec2u{336, 144}}) {
        // Things of a few pixels, far enough from the edges
        std::vector<vec4f> light(usize{size.x} * size.y);
        for (u32 i = 0; i < 12; ++i) {
            const vec2u at{rng.rngf(40.0F, as<f32>(size.x) - 45.0F), rng.rngf(40.0F, as<f32>(size.y) - 45.0F)};
            for (u32 k = 0; k < 9; ++k) {
                light[((at.y + (k / 3)) * size.x) + at.x + (k % 3)] = {0.5F * rng.rngf(), 0.5F * rng.rngf(), 0.5F, 1.0F};
            }
        }
        const auto from = fromLight(size, [&](vec2u p) { return light[(p.y * size.x) + p.x]; });
        const auto run = [&](const Grading& grading) {
            Finish finish;
            return look(*from, [&](Graph& g, const GraphImage& lit) { return finish.develop(g, flatView(size), lit, grading); });
        };
        const vec3f before = run(PLAIN).sumOfLight();
        for (const f32 bloom : {0.04F, 0.5F, 1.0F}) {
            const vec3f after = run({.bloom = bloom, .bloom_size = 0.3F}).sumOfLight();
            EXPECT_LT(glm::distance(after, before), 0.01F * glm::length(before)) << bloom << fmt::format(" in {}", size);
        }
    }
}

// Also in sizes that cannot be halved, where many ways to make mips lose some pixels and double others
TEST(Bloom, ASingleBrightPixelDoesNotFlicker) {
    for (const vec2u size : {vec2u{160, 128}, vec2u{161, 131}}) {
        std::vector<f32> sums;
        std::vector<f32> close;
        std::vector<f32> far;
        for (u32 i = 0; i < 17; ++i) {
            const vec2u at{60 + i, 50 + (i / 3)};
            const auto seen = glow(size, {{at, 90.0F}});
            sums.push_back(seen.sumOfLight().x);
            close.push_back(seen.light(at + vec2u{4, 0}).x);
            f32 sum = 0.0F;  // There it is only a few steps of the 8 bits.
            for (u32 k = 0; k < 64; ++k) {
                sum += seen.light(at + vec2u{k % 8, 14 + (k / 8)}).x;
            }
            far.push_back(sum / 64.0F);
        }
        for (const auto& [name, values, allowed] : {std::tuple{"sum", sums, 0.01F}, std::tuple{"close", close, 0.1F}, std::tuple{"far", far, 0.1F}}) {
            const auto [least, most] = std::ranges::minmax(values);
            EXPECT_GT(least, 0.001F);
            EXPECT_LT(most / least, 1.0F + allowed) << name << fmt::format(" in {}", size);
        }
    }
}

TEST(Bloom, ASparkLightsUpNoWholePicture) {
    const auto normal = glow({128, 128}, {{{64, 64}, 100.0F}});
    const auto spark = glow({128, 128}, {{{64, 64}, 60'000.0F}});
    EXPECT_LT(spark.light({64, 84}).x, 1.1F * normal.light({64, 84}).x);
    EXPECT_GT(spark.light({64, 84}).x, 0.9F * normal.light({64, 84}).x);
}

TEST(Bloom, ItsSizeIsANumber) {
    const auto light = [](f32 size, u32 distance) {
        return glow({256, 256}, {{{128, 128}, 50.0F}}, {.bloom = 1.0F, .bloom_size = size}).light({128 + distance, 128}).x;
    };
    EXPECT_GT(light(0.2F, 2), 2.0F * light(0.9F, 2));
    EXPECT_GT(light(0.9F, 20), 2.0F * light(0.2F, 20));
}

// A window that gets a little larger, or another gfx.scale, must not change the picture.
TEST(Bloom, IsAsWideInEverySizeOfThePicture) {
    const auto light = [](u32 size) {
        const auto seen = glow({size, size}, {{{size / 2, size / 2}, 90.0F}}, {.bloom = 1.0F, .bloom_size = 0.9F});
        f32 sum = 0.0F;
        for (u32 i = 0; i < 64; ++i) {
            sum += seen.light({(size / 2) + 6 + (i % 8), (size / 2) + (i / 8)}).x;
        }
        return sum / 64.0F;
    };
    const f32 smaller = light(126);
    EXPECT_GT(smaller, 0.002F);
    EXPECT_NEAR(light(130) / smaller, 1.0F, 0.1F);
}

// Otherwise sparks would flash when they fly out of the picture.
TEST(Bloom, ThereIsNotMoreLightAtTheSides) {
    const vec2u size{160, 128};
    const auto sum = [&](vec2u at) { return glow(size, {{at, 12.0F}}, {.bloom = 1.0F, .bloom_size = 0.5F}).sumOfLight().x; };
    const f32 middle = sum({80, 64});
    for (const vec2u at : {vec2u{0, 0}, vec2u{159, 127}, vec2u{0, 60}, vec2u{2, 60}, vec2u{80, 127}, vec2u{5, 5}}) {
        EXPECT_NEAR(sum(at) / middle, 1.0F, 0.12F) << fmt::format("at {}", at);
    }
}

// What is just outside of the picture glows into it, so nothing jumps when it comes in.
TEST(Bloom, TheGuardBandGlowsToo) {
    const auto seen = glow({96, 64}, {{{12, 48}, 90.0F}}, ONLY_BLOOM, 16);
    EXPECT_GT(seen.light({0, 32}).x, 0.05F);
    EXPECT_GT(seen.light({0, 32}).x, 2.0F * seen.light({20, 32}).x);
}
