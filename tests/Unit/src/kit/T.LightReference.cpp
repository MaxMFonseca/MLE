#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "../../../TestUtils.h"
#include "kit/light/Inputs.h"
#include "kit/light/Scenes.h"
#include "kit/light/WorldReference.h"
#include "mle/core/Assert.h"
#include "mle/utils/RNG.h"

using namespace mle::light;

namespace {
constexpr f32 PI = glm::pi<f32>();

Place onGround(vec2f at) {
    return {.pos = {at, 0.0F}};
}

/// Irradiance / radiance of a flat shape with these corners. Lambert's formula.
f32 polygon(std::span<const vec3f> corners, const Place& place) {
    f32 sum = 0.0F;
    for (usize i = 0; i < corners.size(); ++i) {
        const vec3f a = glm::normalize(corners[i] - place.pos);
        const vec3f b = glm::normalize(corners[(i + 1) % corners.size()] - place.pos);
        sum += std::acos(glm::dot(a, b)) * glm::dot(glm::normalize(glm::cross(a, b)), place.normal);
    }
    return std::abs(0.5F * sum);
}

constexpr f32 PERCENT = 0.01F;
void expectRatio(f32 value, f32 truth, f32 allowed, std::string_view what) {
    EXPECT_NEAR(value / truth, 1.0F, allowed) << what << ": " << value << " instead of " << truth;
}
}  // namespace

TEST(LightReference, AGlowFollowsTheInverseSquareLaw) {
    Scene scene;
    scene.glows.push_back({.center = {-1.0F, 0.5F, 1.5F}, .half = vec3f{0.25F}, .intensity = {5.0F, 3.0F, 1.0F}});
    // One is straight below, one far away, and one looks along the diagonal of the pixels.
    for (const vec2f at : {vec2f{-1.0F, 0.5F}, vec2f{9.0F, -3.0F}, vec2f{2.0F, 3.0F}, vec2f{-3.2F, -2.0F}}) {
        const Place place = onGround(at);
        const vec3f to = scene.glows[0].center - place.pos;
        const f32 cos_by_d2 = to.z / std::pow(glm::length(to), 3.0F);
        expectRatio(worldIrradiance(scene, place).light[0].r, 5.0F * cos_by_d2, PERCENT, "world");
        expectRatio(worldIrradiance(scene, place).light[0].b, 1.0F * cos_by_d2, PERCENT, "world, another color");
    }
}

TEST(LightReference, AGlowingBallIsAFormula) {
    Scene scene;
    scene.add({.shape = Shape::ELLIPSOID, .center = {0.0F, 0.0F, 2.0F}, .half = vec3f{0.5F}, .material = {.albedo = vec3f{0.0F}, .emission = vec3f{3.0F}}});
    for (const vec2f at : {vec2f{0.0F, 0.0F}, vec2f{1.0F, 2.0F}, vec2f{-7.0F, 4.0F}}) {
        const vec3f to = vec3f{0.0F, 0.0F, 2.0F} - vec3f{at, 0.0F};
        expectRatio(worldIrradiance(scene, onGround(at)).light[0].g, PI * 3.0F * 0.25F * to.z / std::pow(glm::length(to), 3.0F), PERCENT, "world");
    }
}

TEST(LightReference, AWallIsARectangle) {
    const vec2f facing{std::cos(0.35F), std::sin(0.35F)};
    std::array front{vec3f{-3.0F, 0.0F, 0.0F}, vec3f{3.0F, 0.0F, 0.0F}, vec3f{3.0F, 0.0F, 1.0F}, vec3f{-3.0F, 0.0F, 1.0F}};
    std::ranges::transform(front, front.begin(), [&](vec3f corner) { return turn(corner, facing); });
    for (const bool glows : {false, true}) {
        Scene scene;
        scene.sky = vec3f{glows ? 0.0F : 1.0F};
        const Material material{.albedo = vec3f{0.0F}, .emission = vec3f{glows ? 1.0F : 0.0F}};
        scene.add({.shape = Shape::BOX, .center = turn({0.0F, 0.5F, -0.5F}, facing), .half = {3.0F, 0.5F, 1.5F}, .facing = facing, .material = material});
        for (const vec2f before : {vec2f{0.0F, -1.0F}, vec2f{2.0F, -2.0F}, vec2f{-1.0F, -5.0F}}) {
            const Place place{.pos = turn({before, 0.0F}, facing)};
            const f32 wall = polygon(front, place);
            expectRatio(worldIrradiance(scene, place).light[0].g, glows ? wall : PI - wall, PERCENT, "world");
        }
    }
}

TEST(LightReference, TheFrontOfABoxSeesHalfSkyAndHalfGround) {
    Scene scene;
    scene.sky = {0.0F, 0.0F, 1.0F};
    scene.soil = {.albedo = vec3f{0.0F}, .emission = {1.0F, 0.0F, 0.0F}};
    scene.add({.shape = Shape::BOX, .center = {0.0F, 1.0F, 1.0F}, .half = {2.0F, 1.0F, 2.0F}, .material = {.albedo = vec3f{0.0F}}});
    const Place place{.pos = {0.3F, 0.0F, 2.5F}, .normal = {0.0F, -1.0F, 0.0F}};
    const vec3f light = worldIrradiance(scene, place).light[0];
    expectRatio(light.r, 0.5F * PI, PERCENT, "ground");
    expectRatio(light.b, 0.5F * PI, PERCENT, "sky");
}

TEST(LightReference, ALongWallTakesAPartOfTheSky) {
    const Scene scene = unwrap(makeScene("long_wall"));
    for (const f32 distance : {0.5F, 2.0F, 6.0F}) {
        const f32 angle = std::atan2(3.0F, distance);
        expectRatio(worldIrradiance(scene, onGround({0.0F, 2.0F - distance})).light[0].g, PI * 0.5F * (1.0F + std::cos(angle)), PERCENT, "world");
    }
}

/// When everything has the same radiance, all shapes disappear. What is left are the angles, and those have to add up.
TEST(LightReference, InAFurnaceNoShapeMatters) {
    const Scene from = unwrap(makeScene("seed4"));
    Scene scene;
    scene.sky = vec3f{1.0F};
    scene.soil = {.albedo = vec3f{0.0F}, .emission = vec3f{1.0F}};
    scene.ground = Ground{[](vec2f p) { return 0.7F * std::sin(p.x * 0.7F) * std::sin(p.y * 0.8F); }};
    for (Object object : from.objects()) {
        object.material = {.albedo = vec3f{0.0F}, .emission = vec3f{1.0F}, .occluder = object.material.occluder};
        scene.add(object);
    }
    const Inputs in = renderInputs(scene, View{{}, {320, 180}});
    RNG rng{1};
    for (u32 i = 0; i < 8; ++i) {
        const vec2u pixel{rng.rngu(0, 319), rng.rngu(0, 179)};
        const Place place{.pos = in.position(pixel), .normal = in.normal[pixel]};
        const Irradiance world = worldIrradiance(scene, place).light;
        for (usize n = 0; n < NORMALS; ++n) {
            // A normal that leans away from the surface loses the part of the light that is below the surface.
            const f32 truth = n == 0 ? PI : PI * 0.5F * (1.0F + std::cos(glm::radians(30.0F)));
            expectRatio(world.at(n).g, truth, 2.0F * PERCENT, "world");
        }
    }
}

TEST(LightReference, AWallKeepsTheLightOfALampOut) {
    const Scene with = unwrap(makeScene("black_wall"));
    const Scene without = unwrap(makeScene("no_wall"));
    const Place behind = onGround({1.0F, 0.0F});
    const vec3f sky = PI * with.sky;
    const WorldAnswer dark = worldIrradiance(with, behind);
    const WorldAnswer lit = worldIrradiance(without, behind);
    EXPECT_LT(dark.light[0].r, sky.r);
    EXPECT_GT(lit.light[0].r, 4.0F * sky.r);
    expectRatio(dark.kept_out.r, lit.light[0].r - sky.r, PERCENT, "what the wall keeps out");
    EXPECT_EQ(lit.kept_out, vec3f{0.0F});
}
