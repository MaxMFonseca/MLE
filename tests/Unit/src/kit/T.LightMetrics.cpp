#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "../../../TestUtils.h"
#include "kit/light/Metrics.h"

using namespace mle::light;

TEST(LightMetrics, ErrorsAreRelativeWithASign) {
    const std::vector<vec3f> truth(200, vec3f{1.0F, 2.0F, 3.0F});
    std::vector<vec3f> results = truth;
    EXPECT_EQ(compare(results, truth).mean, 0.0F);

    // Half of the places are 10% too bright, the others 30% too dark.
    for (usize i = 0; i < results.size(); ++i) {
        results[i] *= i % 2 == 0 ? 1.1F : 0.7F;
    }
    const Errors errors = compare(results, truth);
    EXPECT_NEAR(errors.mean, 0.2F, 1e-4F);
    EXPECT_NEAR(errors.bias, -0.1F, 1e-4F);
    EXPECT_NEAR(errors.p99, 0.3F, 1e-4F);

    // A wrong color with the right brightness is an error, too.
    EXPECT_GT(compare(std::vector<vec3f>(200, vec3f{3.0F, 2.0F, 1.0F}), truth).mean, 0.5F);
}

TEST(LightMetrics, DarkPlacesCountComparedToTheRestOfThePicture) {
    std::vector<vec3f> truth(100, vec3f{1.0F});
    truth[0] = vec3f{0.0F};
    std::vector<vec3f> results = truth;
    results[0] = vec3f{0.01F};
    // 1% of a normal place is 10% of the floor, however dark the place itself is.
    EXPECT_NEAR(compare(results, truth).p99, 0.0F, 1e-6F);
    EXPECT_NEAR(compare(results, truth).mean * 100.0F, 0.1F, 0.01F);
}

TEST(LightMetrics, WhatIsNotANumberIsNeverGood) {
    const std::vector<vec3f> truth(100, vec3f{1.0F});
    std::vector<vec3f> results = truth;
    results[7].g = std::nanf("");
    EXPECT_EQ(compare(results, truth).mean, inf<f32>());
    results[7].g = inf<f32>();
    EXPECT_EQ(compare(results, truth).mean, inf<f32>());
}

TEST(LightMetrics, LeakIsThePartThatGetsThroughWalls) {
    const std::vector<vec3f> truth{vec3f{0.1F}, vec3f{0.1F}, vec3f{1.0F}};
    const std::vector<vec3f> kept_out{vec3f{1.0F}, vec3f{1.0F}, vec3f{0.0F}};
    EXPECT_NEAR(leak(truth, truth, kept_out), 0.0F, 1e-6F);
    EXPECT_NEAR(leak(std::vector{vec3f{1.1F}, vec3f{1.1F}, vec3f{1.0F}}, truth, kept_out), 1.0F, 1e-5F);
    EXPECT_NEAR(leak(std::vector{vec3f{0.35F}, vec3f{0.35F}, vec3f{9.0F}}, truth, kept_out), 0.25F, 1e-5F) << "only places in shadow count";
    EXPECT_TRUE(std::isnan(leak(truth, truth, std::vector<vec3f>(3, vec3f{0.0F})))) << "no shadow, no leak";
}

TEST(LightMetrics, ResultsBetweenPixelsDontMixSurfaces) {
    Scene scene;
    scene.add({.shape = Shape::BOX, .center = {2.0F, 0.0F, 0.5F}, .half = {1.0F, 2.0F, 0.5F}});
    const Inputs in = renderInputs(scene, View{{.pitch = glm::half_pi<f32>(), .distance = 500.0F, .fov_y = 0.02F}, {96, 54}, 4});
    // The light is the x coordinate, and on the box 100
    const auto light = [&](vec2u pixel) { return vec3f{in.depth[pixel] < in.ground[pixel] ? 100.0F : in.position(pixel).x}; };
    for (const f32 x : {-3.0F, -2.96F, -2.9F, 0.0F, 0.9F, 0.97F}) {
        const Place place{.pos = {x, 0.1F, 0.0F}};
        EXPECT_NEAR(irradianceAt(in, place, light).r, x, 0.2F) << "next to the box";
    }
    const Place on_top{.pos = {1.05F, 0.1F, 1.0F}};
    EXPECT_NEAR(irradianceAt(in, on_top, light).r, 100.0F, 1e-3F);
}
