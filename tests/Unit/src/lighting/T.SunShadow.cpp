#include <cmath>
#include <numbers>
#include <utility>

#include "TestUtils.h"
#include "mle/lighting/GBuffer.h"
#include "mle/lighting/SunShadow.h"
#include "mle/utils/RNG.h"

namespace {
constexpr u32 SIZE = 2048;

struct Random {
    ViewData view{};
    SunShadow::CI ci{};
};
/// A camera from above, a sun, and ground with hills
Random randomView(RNG& rng) {
    Random ret{
        .ci = {.sun_dir = {rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), rng.rngf(0.05F, 1.0F)}, .heights = {rng.rngf(-5.0F, 0.0F), rng.rngf(0.0F, 14.0F)}}};
    const f32 pitch = rng.rngf(0.9F, 1.55F);
    const f32 yaw = rng.rngf(-3.0F, 3.0F);
    const vec3f target{rng.rngf(-300.0F, 300.0F), rng.rngf(-300.0F, 300.0F), rng.rngf(0.0F, 5.0F)};
    const vec3f back{std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)};
    auto camera = Camera::lookAt(target + (back * rng.rngf(8.0F, 40.0F)), target);
    camera.fov = rng.rngf(0.6F, 1.0F);
    ret.view = viewData(camera, {.visible = {1920, 1080}, .guard = rng.rngf() < 0.5F ? 64U : 0U});
    return ret;
}
vec3f inMap(const SunShadow& shadow, vec3f pos) {
    return vec3f{shadow.view_proj * vec4f{pos, 1.0F}};
}
}  // namespace

TEST(SunShadow, HasEverythingThatIsSeenAndWhatIsBetweenItAndTheSun) {
    RNG rng{5};
    for (u32 i = 0; i < 1'000; ++i) {
        const auto [view, ci] = randomView(rng);
        const auto shadow = SunShadow::fit(view, ci, SIZE);
        // Every second one in a corner of the picture, because there is the edge of the map
        const vec2f pixel = i % 2 == 0 ? vec2f{i % 4 == 0 ? 1.0F : -1.0F, i % 8 < 4 ? 1.0F : -1.0F} : vec2f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F)};
        const vec3f far_away{view.view_proj_inv * vec4f{pixel, 0.0F, 1.0F}};
        const f32 z = i % 2 == 0 ? ci.heights.x : std::min(rng.rngf(ci.heights.x, ci.heights.y), view.eye.z - 0.1F);
        const vec3f seen = view.eye + (far_away * ((z - view.eye.z) / far_away.z));
        const vec3f place = inMap(shadow, seen);
        const f32 border = 1.0F - (2.0F * SHADOW_RADIUS / SIZE);
        ASSERT_LT(std::max(std::abs(place.x), std::abs(place.y)), border) << i;
        ASSERT_GE(place.z, 0.0F) << i;

        const vec3f caster = seen + (ci.sun_dir * (rng.rngf() * (ci.heights.y - z) / ci.sun_dir.z));
        const vec3f above = inMap(shadow, caster);
        ASSERT_NEAR(above.x, place.x, 1e-3F) << i;
        ASSERT_NEAR(above.y, place.y, 1e-3F) << i;
        ASSERT_GE(above.z, place.z - 1e-5F) << i;
        ASSERT_LE(above.z, 1.0001F) << i;
        ASSERT_TRUE(Frustum{shadow.view_proj}.intersects(Sphere{caster, 0.1F})) << i;
    }
}

// A portrait or a camera behind somebody is between the lowest and the highest thing, and sees the horizon.
TEST(SunShadow, GoesAsFarAsItSaysForCamerasInTheMiddle) {
    RNG rng{8};
    for (const f32 height : {0.0F, 0.5F, 1.5F, 9.9F, 10.0F, 10.1F, 30.0F}) {
        for (const f32 up : {-3.0F, -0.6F, -0.2F, 0.0F, 0.1F, 0.6F}) {
            const auto camera = Camera::lookAt({5.0F, 7.0F, height}, {5.0F, 8.0F, height + up});
            const auto view = viewData(camera, {.visible = {1920, 1080}});
            for (const vec3f sun : {vec3f{0.5F, 0.3F, 0.8F}, vec3f{0.0F, -0.8F, 0.3F}}) {
                const auto shadow = SunShadow::fit(view, {.sun_dir = sun, .heights = {0.0F, 10.0F}, .distance = 60.0F}, SIZE);
                for (u32 i = 0; i < 500; ++i) {
                    const vec3f ray{view.view_proj_inv * vec4f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), 0.0F, 1.0F}};
                    const vec3f seen = view.eye + (ray * rng.rngf(0.0F, 60.0F));
                    if (seen.z < 0.0F || seen.z > 10.0F) {
                        continue;
                    }
                    const vec3f place = inMap(shadow, seen);
                    ASSERT_LT(std::max(std::abs(place.x), std::abs(place.y)), 1.0F - (2.0F * SHADOW_RADIUS / SIZE))
                        << height << " " << up << fmt::format(" at {}", seen);
                    ASSERT_GE(place.z, 0.0F) << height << " " << up;
                    ASSERT_LE(place.z, 1.0001F) << height << " " << up;
                }
                EXPECT_LT(shadow.pixel * SIZE, 180.0F) << "most of the map is for nothing";
            }
        }
    }
}

TEST(SunShadow, MovesInWholePixels) {
    RNG rng{6};
    for (u32 i = 0; i < 200; ++i) {
        const vec3f sun{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), rng.rngf(0.1F, 1.0F)};
        const auto shadow_at = [&](vec3f target, f32 yaw) {
            const vec3f back = glm::angleAxis(yaw, vec3f{0.0F, 0.0F, 1.0F}) * vec3f{0.0F, -8.0F, 22.0F};
            return SunShadow::fit(viewData(Camera::lookAt(target + back, target), {.visible = {1920, 1080}}), {.sun_dir = sun}, SIZE);
        };
        const vec3f target{rng.rngf(-50.0F, 50.0F), rng.rngf(-50.0F, 50.0F), 0.0F};
        const auto before = shadow_at(target, 0.0F);
        const auto after = shadow_at(target + vec3f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), 0.0F}, rng.rngf(-3.0F, 3.0F));
        ASSERT_EQ(before.pixel, after.pixel) << i;
        const vec2f moved = vec2f{inMap(after, target) - inMap(before, target)} * (SIZE * 0.5F);
        ASSERT_NEAR(moved.x, std::round(moved.x), 0.02F) << i;
        ASSERT_NEAR(moved.y, std::round(moved.y), 0.02F) << i;
    }
}

TEST(SunShadow, ChangesItsSizeRarelyWhenTheCameraZooms) {
    f32 before = 0.0F;
    u32 changes = 0;
    for (u32 i = 0; i < 2'000; ++i) {
        const f32 distance = 20.0F + (0.01F * as<f32>(i));
        const auto view = viewData(Camera::lookAt({0.0F, 0.0F, distance}, {}), {.visible = {1920, 1080}});
        const auto shadow = SunShadow::fit(view, {.heights = {0.0F, 3.0F}}, SIZE);
        changes += shadow.pixel != std::exchange(before, shadow.pixel) ? 1 : 0;
        const vec3f corner = inMap(shadow, view.eye + (vec3f{view.view_proj_inv * vec4f{1.0F, 1.0F, 0.0F, 1.0F}} * distance));
        ASSERT_LT(glm::length(vec2f{corner}), 1.0F - (2.0F * SHADOW_RADIUS / SIZE)) << "the filter has no space";
        ASSERT_GT(glm::length(vec2f{corner}), 0.9F) << "most of the map is for nothing";
    }
    EXPECT_LE(changes, 10U) << "each time, all edges of shadows move a little";
}

// The front of a triangle has to be the same one for the camera and for the sun, or Cull does the opposite in shadows.
TEST(SunShadow, DoesNotMirror) {
    RNG rng{7};
    const auto area = [](const mat4f& view_proj, vec3f sun) {  // Of a triangle that faces the sun
        const auto corner = [&](vec3f pos) {
            const vec4f p = view_proj * vec4f{pos, 1.0F};
            return vec2f{p} / p.w;
        };
        const vec3f side = glm::normalize(glm::cross(sun, vec3f{1.0F, 0.0F, 0.0F}));
        const vec2f a = corner(side) - corner({});
        const vec2f b = corner(glm::cross(sun, side)) - corner({});
        return (a.x * b.y) - (a.y * b.x);
    };
    for (u32 i = 0; i < 100; ++i) {
        const auto [view, ci] = randomView(rng);
        const vec3f sun = glm::normalize(ci.sun_dir);
        const auto from_there = viewData(Camera::lookAt(sun * 100.0F, {}), {.visible = {100, 100}});
        ASSERT_GT(area(SunShadow::fit(view, ci, SIZE).view_proj, sun) * area(from_there.view_proj, sun), 0.0F) << i;
    }
}

TEST(SunShadow, WorksForEveryCameraAndSun) {
    const std::vector<Camera> cameras = {
        Camera::lookAt({0.0F, 0.0F, 20.0F}, {0.0F, 0.0F, 0.0F}),   // Straight down
        Camera::lookAt({0.0F, 0.0F, 1.5F}, {0.0F, 3.0F, 1.5F}),    // A portrait, which sees the horizon
        Camera::lookAt({0.0F, 0.0F, 50.0F}, {0.0F, 3.0F, 80.0F}),  // Up, from above of everything
        Camera::lookAt({0.0F, 0.0F, -20.0F}, {0.0F, 3.0F, 0.0F}),  // From below
    };
    for (const auto& camera : cameras) {
        for (const vec3f sun : {vec3f{0.0F, 0.0F, 1.0F}, vec3f{1.0F, 0.0F, 0.0F}, vec3f{0.0F, 0.0F, -1.0F}, vec3f{0.0F}, vec3f{0.0F, 3.0F, -0.1F}}) {
            for (const f32 distance : {0.0F, 100.0F, nan<f32>(), inf<f32>()}) {
                const auto shadow =
                    SunShadow::fit(viewData(camera, {.visible = {640, 480}}), {.sun_dir = sun, .heights = {3.0F, 0.0F}, .distance = distance}, SIZE);
                EXPECT_GT(shadow.pixel, 0.0F);
                EXPECT_LT(shadow.pixel, distance <= 100.0F ? 1.0F : 1e5F);
                for (i32 i = 0; i < 4; ++i) {
                    EXPECT_FALSE(glm::any(glm::isnan(shadow.view_proj[i])) || glm::any(glm::isinf(shadow.view_proj[i]))) << fmt::format("{}", sun);
                }
            }
        }
    }
}
