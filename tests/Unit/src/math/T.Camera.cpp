#include <glm/gtc/matrix_transform.hpp>
#include <numbers>

#include "TestUtils.h"
#include "mle/math/Camera.h"
#include "mle/utils/RNG.h"

namespace {
constexpr vec2f SCREEN{1920.0F, 1080.0F};

vec3f randomVec(RNG& rng, f32 range) {
    const f32 x = rng.rngf(-range, range);
    const f32 y = rng.rngf(-range, range);
    return {x, y, rng.rngf(-range, range)};
}

Camera randomCamera(RNG& rng, f32 range) {
    Camera ret = Camera::lookAt(randomVec(rng, range), randomVec(rng, range));
    ret.fov = rng.rngf(0.4F, 1.8F);
    return ret;
}

/// Somewhere else when nothing is seen
vec2f pixelOf(const Camera& camera, vec3f point) {
    return camera.project(point, SCREEN).value_or(vec2f{-1e6F});
}

void expectPixel(std::optional<vec2f> got, vec2f expected, f32 eps) {
    EXPECT_NEAR(glm::distance(got.value_or(vec2f{-1e6F}), expected), 0.0F, eps) << fmt::format("{}", expected);
}
}  // namespace

TEST(Camera, ProjectIsTheOppositeOfRay) {
    RNG rng{1};
    for (int i = 0; i < 2'000; ++i) {
        const Camera camera = randomCamera(rng, 30.0F);
        const vec2f screen{rng.rngf(1.0F, 4'000.0F), rng.rngf(100.0F, 2'000.0F)};
        const vec2f pixel = screen * vec2f{rng.rngf(-0.5F, 1.5F), rng.rngf(-0.5F, 1.5F)};  // Also outside of the screen
        const Ray3f ray = camera.ray(pixel, screen);
        for (const f32 t : {2.0F, 25.0F, 1'000.0F}) {
            expectPixel(camera.project(ray.at(t), screen), pixel, 0.1F);
        }
    }
}

TEST(Camera, IsExactFarAwayFromTheMiddleOfTheWorld) {
    const vec3f far_away{10'000.0F, -10'000.0F, 0.0F};
    const Camera camera = Camera::lookAt(far_away + vec3f{0.0F, -8.0F, 20.0F}, far_away);
    // A float has steps of a millimeter there, and a millimeter is a twentieth of a pixel.
    expectPixel(camera.project(camera.ray({300.0F, 900.0F}, SCREEN).at(25.0F), SCREEN), {300.0F, 900.0F}, 0.1F);
    expectPixel(camera.project(far_away, SCREEN), SCREEN * 0.5F, 0.01F);
}

TEST(Camera, AgreesWithTheUsualMatrices) {
    RNG rng{2};
    int seen = 0;
    for (int i = 0; i < 2'000; ++i) {
        const Camera camera = randomCamera(rng, 20.0F);
        const vec3f forward = camera.turn * vec3f{0.0F, 1.0F, 0.0F};
        const mat4f view = glm::lookAtRH(camera.pos, camera.pos + forward, vec3f{0.0F, 0.0F, 1.0F});
        const mat4f proj = glm::perspectiveRH_ZO(camera.fov, SCREEN.x / SCREEN.y, 0.5F, 100.0F);
        const vec3f point = randomVec(rng, 20.0F);
        const vec4f clip = proj * view * vec4f{point, 1.0F};
        if (clip.w < 0.0F) {
            EXPECT_FALSE(camera.project(point, SCREEN).has_value());
        } else if (clip.w > 1.0F) {
            ++seen;
            const vec2f expected = (vec2f{clip.x, -clip.y} / clip.w * 0.5F + 0.5F) * SCREEN;
            expectPixel(camera.project(point, SCREEN), expected, 0.02F + (glm::length(expected) * 1e-4F));
        }
    }
    EXPECT_GT(seen, 500);
}

// What shaders draw has to be where the cursor finds it, also with a guard band around the screen.
TEST(Camera, ShadersSeeTheSameAsProject) {
    RNG rng{4};
    int seen = 0;
    for (int i = 0; i < 2'000; ++i) {
        const Camera camera = randomCamera(rng, 20.0F);
        const vec3f point = randomVec(rng, 20.0F);
        const f32 guard = i % 2 == 0 ? 64.0F : 0.0F;
        const vec4f clip = camera.toPicture(SCREEN, guard) * camera.fromWorld() * vec4f{point, 1.0F};
        const f32 distance = glm::dot(point - camera.pos, camera.turn * vec3f{0.0F, 1.0F, 0.0F});
        EXPECT_NEAR(clip.w, distance, 1e-4F);
        if (distance > 1.0F) {
            ++seen;
            const vec2f pixel = (vec2f{clip} / clip.w * 0.5F + 0.5F) * (SCREEN + (2.0F * guard));
            expectPixel(camera.project(point, SCREEN), pixel - guard, 0.02F + (glm::length(pixel) * 1e-4F));
            EXPECT_NEAR(clip.z / clip.w, camera.near / distance, 1e-6F) << "1 at `near`, 0 far away";
        }
    }
    EXPECT_GT(seen, 500);
}

TEST(Camera, LooksAlongYWithoutATurn) {
    const Camera camera{.pos = {1.0F, 2.0F, 3.0F}};
    expectPixel(camera.project({1.0F, 12.0F, 3.0F}, SCREEN), SCREEN * 0.5F, 1e-3F);
    EXPECT_GT(pixelOf(camera, {2.0F, 12.0F, 3.0F}).x, SCREEN.x * 0.5F) << "x is on the right";
    EXPECT_LT(pixelOf(camera, {1.0F, 12.0F, 4.0F}).y, SCREEN.y * 0.5F) << "z is up";
    // The angle is between the top and the bottom.
    const f32 top = 10.0F * std::tan(camera.fov * 0.5F);
    expectPixel(camera.project({1.0F, 12.0F, 3.0F + top}, SCREEN), {SCREEN.x * 0.5F, 0.0F}, 1e-2F);
}

TEST(Camera, HasItsTargetInTheMiddle) {
    RNG rng{3};
    for (int i = 0; i < 100; ++i) {
        const vec3f target = randomVec(rng, 20.0F);
        const Camera camera = Camera::lookAt(target + vec3f{0.0F, 0.0F, 5.0F} + randomVec(rng, 4.0F), target);
        expectPixel(camera.project(target, SCREEN), SCREEN * 0.5F, 0.01F);
        EXPECT_LT(pixelOf(camera, target + vec3f{0.0F, 0.0F, 0.1F}).y, SCREEN.y * 0.5F) << "and does not lie on the side";
    }
}

TEST(Camera, StraightDownHasYAtTheTop) {
    const Camera camera = Camera::lookAt({5.0F, 5.0F, 20.0F}, {5.0F, 5.0F, 0.0F});
    expectPixel(camera.project({5.0F, 5.0F, 0.0F}, SCREEN), SCREEN * 0.5F, 1e-2F);
    EXPECT_LT(pixelOf(camera, {5.0F, 6.0F, 0.0F}).y, SCREEN.y * 0.5F);
    EXPECT_GT(pixelOf(camera, {6.0F, 5.0F, 0.0F}).x, SCREEN.x * 0.5F);
}

TEST(Camera, StraightDownHasYAtTheTopWithANegativeZeroToo) {
    const Camera camera = Camera::lookAt({0.0F, 0.0F, 20.0F}, {-0.0F, -0.0F, 0.0F});
    EXPECT_LT(pixelOf(camera, {0.0F, 1.0F, 0.0F}).y, SCREEN.y * 0.5F);
    EXPECT_GT(pixelOf(camera, {1.0F, 0.0F, 0.0F}).x, SCREEN.x * 0.5F);
}

TEST(Camera, SurvivesNonsense) {
    const Camera camera = Camera::lookAt({0.0F, -5.0F, 5.0F}, {0.0F, 0.0F, 0.0F});
    // A minimized window
    const vec3f middle = camera.ray({0.0F, 0.0F}, {0.0F, 0.0F}).direction();
    EXPECT_NEAR(glm::distance(middle, camera.ray(SCREEN * 0.5F, SCREEN).direction()), 0.0F, 1e-6F);
    EXPECT_FALSE(camera.project(camera.pos, SCREEN).has_value());
    EXPECT_FALSE(camera.project(vec3f{nan<f32>()}, SCREEN).has_value());
    EXPECT_FALSE(camera.project({inf<f32>(), 0.0F, 0.0F}, SCREEN).has_value());
    EXPECT_FALSE((Camera{.fov = 0.0F}.project({1.0F, 5.0F, 0.0F}, SCREEN).has_value()));
    EXPECT_EQ(Camera::lookAt(vec3f{1.0F}, vec3f{1.0F}).ray({0.0F, 0.0F}, {0.0F, 0.0F}).direction(), (vec3f{0.0F, 1.0F, 0.0F}));
}

// Flat water shows what this camera sees, with left and right changed.
TEST(Camera, IsOnTheOtherSideOfWater) {
    for (const vec3f target : {vec3f{3, 7, 1}, vec3f{-4, 2, 0}, vec3f{0.5F, 0.5F, 2}}) {
        Camera camera = Camera::lookAt({1, -8, 14}, target);
        camera.fov = 0.9F;
        camera.near = 0.3F;
        const Camera other = camera.mirrored(1.5F);
        EXPECT_NEAR(other.pos.z, 3.0F - 14.0F, 1e-5F);
        EXPECT_EQ(other.fov, camera.fov);
        EXPECT_EQ(other.near, camera.near);
        for (const vec3f p : {vec3f{0, 0, 2}, vec3f{4, 3, 5}, vec3f{-3, 6, 1.5F}, vec3f{2, -1, 3}}) {
            const auto in_water = camera.project({p.x, p.y, 3.0F - p.z}, SCREEN);
            const auto seen = other.project(p, SCREEN);
            ASSERT_TRUE(in_water && seen);
            EXPECT_NEAR(seen->x, SCREEN.x - in_water->x, 0.01F);
            EXPECT_NEAR(seen->y, in_water->y, 0.01F);
        }
    }
}
