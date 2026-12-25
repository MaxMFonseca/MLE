#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "../../../TestUtils.h"
#include "kit/light/Inputs.h"
#include "kit/light/Scenes.h"
#include "mle/core/Assert.h"
#include "mle/utils/RNG.h"

using namespace mle::light;

namespace {
/// One of each shape on hilly ground.
Scene shapes() {
    Scene scene;
    scene.ground = Ground{[](vec2f p) { return 0.6F * std::sin(p.x) * std::cos(p.y * 0.8F); }, 8.0F, 0.5F};
    scene.add({.shape = Shape::BOX, .center = {-2.0F, 1.0F, 1.0F}, .half = {1.0F, 0.5F, 1.5F}, .facing = {0.6F, 0.8F}});
    scene.add({.shape = Shape::CYLINDER, .center = {2.0F, 0.0F, 0.5F}, .half = {0.7F, 0.4F, 1.5F}, .facing = {0.8F, -0.6F}});
    scene.add({.shape = Shape::ELLIPSOID, .center = {0.5F, -1.0F, 2.5F}, .half = {1.5F, 1.0F, 0.3F}, .facing = {0.0F, 1.0F}});
    return scene;
}

bool isInside(const Object& object, vec3f pos) {
    const vec3f p = turnBack(pos - object.center, object.facing) / object.half;
    switch (object.shape) {
        case Shape::ELLIPSOID:
            return glm::length(p) < 1.0F;
        case Shape::BOX:
            return std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)}) < 1.0F;
        case Shape::CYLINDER:
            return glm::length(vec2f{p}) < 1.0F && std::abs(p.z) < 1.0F;
    }
    MLE_UNREACHABLE;
}

vec3f randomDirection(RNG& rng) {
    const f32 z = rng.rngf(-1.0F, 1.0F);
    const f32 angle = rng.rngf(0.0F, glm::two_pi<f32>());
    const f32 side = std::sqrt(1.0F - (z * z));
    return {side * std::cos(angle), side * std::sin(angle), z};
}
}  // namespace

TEST(LightScene, RaysHitWhatSmallStepsHit) {
    const Scene scene = shapes();
    RNG rng{1};
    u32 on_objects = 0;
    u32 on_ground = 0;
    for (u32 i = 0; i < 150; ++i) {
        const vec3f origin{rng.rngf(-4.0F, 4.0F), rng.rngf(-4.0F, 4.0F), rng.rngf(3.0F, 5.0F)};
        const vec3f target{rng.rngf(-3.0F, 3.0F), rng.rngf(-2.0F, 2.0F), rng.rngf(0.0F, 3.0F)};
        const vec3f dir = i % 5 == 0 ? randomDirection(rng) : glm::normalize(target - origin);
        const Hit hit = scene.cast(origin, dir, 12.0F);

        constexpr f32 STEP = 0.01F;
        constexpr u32 STEPS = 1200;
        u32 step = 0;
        const Object* object = nullptr;
        for (; step < STEPS; ++step) {
            const vec3f pos = origin + (dir * (STEP * as<f32>(step)));
            const auto it = std::ranges::find_if(scene.objects(), [&](const Object& o) { return isInside(o, pos); });
            object = it != scene.objects().end() ? &*it : nullptr;
            if (object != nullptr || pos.z < scene.ground.height(vec2f{pos})) {
                break;
            }
        }
        if (step == STEPS) {
            // Steps can miss a corner, but then the ray is inside for less than a step.
            EXPECT_TRUE(!hit.any() || !scene.cast(origin + (dir * (hit.t + STEP)), dir, STEP).any());
            continue;
        }
        ASSERT_TRUE(hit.any());
        EXPECT_NEAR(hit.t, STEP * as<f32>(step), 2.0F * STEP);
        EXPECT_EQ(hit.object, object);
        EXPECT_TRUE(scene.blocked(origin, dir, hit.t + STEP));
        EXPECT_FALSE(scene.blocked(origin, dir, hit.t - STEP));
        (object != nullptr ? on_objects : on_ground)++;
    }
    EXPECT_GT(on_objects, 30U);
    EXPECT_GT(on_ground, 30U);
}

TEST(LightScene, NormalsAreAtARightAngleToTheSurface) {
    const Scene scene = shapes();
    RNG rng{2};
    u32 checked = 0;
    for (u32 i = 0; i < 600; ++i) {
        const vec3f origin{rng.rngf(-4.0F, 4.0F), rng.rngf(-4.0F, 4.0F), 4.0F};
        const vec3f dir = randomDirection(rng);
        const Hit hit = scene.cast(origin, dir, 12.0F);
        if (!hit.any()) {
            continue;
        }
        const vec3f pos = origin + (dir * hit.t);
        const vec3f normal = scene.normal(hit, pos);
        EXPECT_NEAR(glm::length(normal), 1.0F, 1e-4F);
        EXPECT_LT(glm::dot(normal, dir), 0.0F) << "it points to where the ray comes from";

        for (const vec3f beside : {vec3f{2e-3F, 0.0F, 0.0F}, vec3f{0.0F, 2e-3F, 0.0F}}) {
            const Hit other = scene.cast(origin + beside, dir, 12.0F);
            const vec3f along = origin + beside + (dir * other.t) - pos;
            // Not around an edge, and not where the surface is nearly parallel to the ray.
            if (other.object == hit.object && glm::length(along) < 5e-3F && glm::dot(scene.normal(other, pos + along), normal) > 0.99F) {
                EXPECT_NEAR(glm::dot(glm::normalize(along), normal), 0.0F, 0.05F);
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 200U);
}

TEST(LightScene, ALampFollowsTheInverseSquareLawAndThrowsShadows) {
    Scene scene;
    scene.lamps.push_back({.pos = {0.0F, 0.0F, 1.0F}, .intensity = {8.0F, 4.0F, 2.0F}, .reach = 10.0F});
    const vec3f up{0.0F, 0.0F, 1.0F};
    EXPECT_NEAR(scene.direct({0.0F, 0.0F, 0.0F}, up).r, 8.0F, 0.05F);
    EXPECT_NEAR(scene.direct({1.0F, 0.0F, 0.0F}, up).g, 4.0F * 0.5F * glm::one_over_root_two<f32>(), 0.02F);
    EXPECT_EQ(scene.direct({0.0F, 11.0F, 0.0F}, up), vec3f{0.0F}) << "out of reach";
    EXPECT_EQ(scene.direct({0.0F, 0.0F, 2.0F}, up), vec3f{0.0F}) << "behind the surface";

    scene.add({.shape = Shape::BOX, .center = {1.0F, 0.0F, 0.5F}, .half = {0.1F, 1.0F, 1.0F}});
    EXPECT_EQ(scene.direct({2.0F, 0.0F, 0.0F}, up), vec3f{0.0F}) << "behind a wall";
    EXPECT_GT(scene.direct({-2.0F, 0.0F, 0.0F}, up).r, 0.5F);
}

TEST(LightScene, ASeedIsAlwaysTheSameScene) {
    const auto places = [](std::string_view name) {
        const Scene scene = unwrap(makeScene(name));
        std::vector<vec3f> ret;
        std::ranges::transform(scene.objects(), std::back_inserter(ret), &Object::center);
        std::ranges::transform(scene.glows, std::back_inserter(ret), &Glow::center);
        return ret;
    };
    EXPECT_EQ(places("seed7"), places("seed7"));
    EXPECT_NE(places("seed7"), places("seed8"));
    for (const auto name : sceneNames()) {
        EXPECT_TRUE(makeScene(name)) << name;
    }
    for (const auto name : {"", "seed", "seed-1", "seed1x", "nothing"}) {
        EXPECT_FALSE(makeScene(name)) << name;
    }
}

TEST(LightInputs, TheGuardBandOnlyAddsABorder) {
    const Scene scene = unwrap(makeScene("yard"));
    const Inputs plain = renderInputs(scene, View{{}, {160, 90}});
    const Inputs wide = renderInputs(scene, View{{}, {160, 90}, 16});
    ASSERT_EQ(wide.depth.size(), (vec2u{192, 122}));
    u32 different = 0;
    for (u32 y = 0; y < 90; ++y) {
        for (u32 x = 0; x < 160; ++x) {
            const vec2u a{x, y};
            const vec2u b = a + 16U;
            const bool same = std::abs(plain.depth[a] - wide.depth[b]) < 1e-3F && glm::distance(plain.source[a], wide.source[b]) < 1e-3F &&
                              glm::distance(plain.media[a].emission, wide.media[b].emission) < 1e-3F;
            different += same ? 0U : 1U;
        }
    }
    // Rounding can decide about a pixel on an edge.
    EXPECT_LT(different, 5U);
}

TEST(LightInputs, GlowsKeepTheirPowerAtAnySize) {
    Scene scene;
    scene.glows.push_back({.center = {2.0F, 1.0F, 1.5F}, .half = vec3f{0.15F}, .intensity = {1.0F, 2.0F, 3.0F}});
    // The leaves above it hide it from the camera, but it still is there for the ground.
    scene.add({.shape = Shape::ELLIPSOID, .center = {2.0F, 0.5F, 3.0F}, .half = {2.0F, 2.0F, 0.2F}, .material = {.occluder = Occluder::THIN}});
    for (const vec2u size : {vec2u{96, 54}, vec2u{640, 360}}) {
        const Inputs in = renderInputs(scene, View{{}, size});
        vec3f power{0.0F};
        f32 height = 0.0F;
        for (u32 y = 0; y < size.y; ++y) {
            for (u32 x = 0; x < size.x; ++x) {
                const Media& media = in.media[{x, y}];
                const vec3f ray = in.view.ray(vec2f{x, y} + 0.5F);
                const f32 depth = (media.height - in.view.eye().z) / ray.z;
                const f32 area = depth * depth * glm::length(in.view.stepX()) * glm::length(in.view.stepY()) / glm::length(ray);
                power += media.emission * area;
                height += media.emission.g * area * media.height;
            }
        }
        EXPECT_NEAR(power.r, 1.0F, 0.02F) << size.x;
        EXPECT_NEAR(power.b, 3.0F, 0.06F) << size.x;
        EXPECT_NEAR(height / power.g, 1.5F, 0.01F) << size.x;
    }
}

TEST(LightInputs, TheSourceIsDirectLightWithShadowsAndEmission) {
    Scene scene;
    scene.soil.albedo = {0.8F, 0.4F, 0.2F};
    scene.sun = vec3f{2.0F};
    scene.sun_dir = {0.0F, 0.0F, 1.0F};
    scene.add({.shape = Shape::BOX,
               .center = {0.0F, 0.0F, 3.0F},
               .half = {1.0F, 1.0F, 0.1F},
               .material = {.albedo = vec3f{0.0F}, .emission = vec3f{4.0F}, .gi_scale = 0.25F}});
    const Inputs in = renderInputs(scene, View{{.pitch = 1.0F}, {320, 180}});
    const auto at = [&](vec3f pos) { return vec2u{in.view.project(pos)}; };

    const vec3f lit = in.source[at({4.0F, 0.0F, 0.0F})];
    EXPECT_NEAR(lit.r, 0.8F * 2.0F * glm::one_over_pi<f32>(), 1e-3F);
    EXPECT_NEAR(lit.b, 0.2F * 2.0F * glm::one_over_pi<f32>(), 1e-3F);
    EXPECT_EQ(in.source[at({0.0F, -0.5F, 0.0F})], vec3f{0.0F}) << "in the shadow of the box";
    EXPECT_NEAR(in.source[at({0.0F, 0.0F, 3.1F})].g, 1.0F, 1e-3F) << "gi_scale";
}
