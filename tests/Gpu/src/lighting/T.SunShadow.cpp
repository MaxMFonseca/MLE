#include <algorithm>
#include <cmath>
#include <vector>

#include "Stage.h"

namespace {
constexpr vec3f UP{0.0F, 0.0F, 1.0F};

LightProbe at(vec3f pos, vec3f normal = UP) {
    return {.pos = pos, .normal = normal, .to_eye = UP, .to_light = UP, .albedo = vec3f{1.0F}, .roughness = 1.0F, .metal = 0.0F, .occlusion = 1.0F};
}
/// How much sun gets to some places of flat ground
std::vector<f32> sunAt(const Stage& stage, const Shot& shot, const std::vector<vec3f>& places) {
    std::vector<LightProbe> probes;
    std::ranges::transform(places, std::back_inserter(probes), [](vec3f pos) { return at(pos); });
    std::vector<f32> ret;
    std::ranges::transform(probeLight(stage, shot, probes), std::back_inserter(ret), [](const auto& result) { return result.shadow; });
    return ret;
}
}  // namespace

TEST(SunShadow, TheEdgeIsSoftAndInTheRightPlace) {
    Stage stage;
    stage.ground();
    stage.box({0.0F, 0.0F, 2.0F}, {1.0F, 1.0F, 0.5F});  // It floats, with the sun straight above.
    std::vector<vec3f> places;
    for (i32 i = -20; i <= 20; ++i) {
        places.emplace_back(1.0F + (as<f32>(i) * 0.005F), 0.1F, 0.0F);
    }
    const auto sun = sunAt(stage, {.shadow = true}, places);
    EXPECT_TRUE(std::ranges::is_sorted(sun, [](f32 a, f32 b) { return a < b - 1e-5F; }));
    EXPECT_EQ(sun.front(), 0.0F);
    EXPECT_NEAR(sun[20], 0.5F, 0.15F) << "half of the sun at the edge";
    EXPECT_NEAR(sun.back(), 1.0F, 1e-5F);
    EXPECT_GT(std::ranges::count_if(sun, [](f32 s) { return s > 0.05F && s < 0.95F; }), 8) << "it takes some pixels from dark to bright";
}

TEST(SunShadow, EdgesStayWhereTheyAreWhenTheCameraMoves) {
    Stage stage;
    stage.ground();
    stage.box({0.0F, 0.0F, 1.0F}, {1.0F, 0.7F, 1.0F}, {}, glm::angleAxis(0.4F, UP));
    stage.ball({3.0F, 1.0F, 1.0F}, vec3f{1.0F});
    std::vector<vec3f> places;
    for (i32 y = 0; y < 60; ++y) {
        for (i32 x = 0; x < 60; ++x) {
            places.push_back(vec3f{-2.0F, -2.0F, 0.0F} + (vec3f{x, y, 0.0F} * 0.1F));
        }
    }
    Shot shot{.day = {.sun_dir = {0.4F, 0.3F, 0.8F}}, .shadow = true};
    const auto before = sunAt(stage, shot, places);
    EXPECT_GT(std::ranges::count_if(before, [](f32 s) { return s > 0.1F && s < 0.9F; }), 30);
    for (u32 step = 1; step <= 12; ++step) {
        const auto s = as<f32>(step);
        const vec3f target{0.0037F * s, 0.0051F * s, 0.0F};  // Less than a pixel of the map in each step
        const f32 turn = s > 6.0F ? 0.5F * s : 0.0F;
        shot.camera = Camera::lookAt(target + (glm::angleAxis(turn, UP) * vec3f{0.0F, -7.49F, 22.54F}), target);
        const auto now = sunAt(stage, shot, places);
        for (usize i = 0; i < places.size(); ++i) {
            ASSERT_NEAR(now[i], before[i], 0.01F) << "step " << step << fmt::format(", at {}", places[i]);
        }
    }
}

// Behind the end of the map nothing is in the way of the sun, on all sides.
TEST(SunShadow, FarAwayGroundIsInTheSun) {
    Stage stage;
    stage.ground();
    for (const vec3f sun : {vec3f{0.0F, -0.6F, 0.8F}, vec3f{0.0F, 0.6F, 0.8F}, vec3f{0.9F, 0.0F, 0.3F}}) {
        const Shot shot{.camera = Camera::lookAt({0.0F, 0.0F, 12.0F}, {0.0F, 20.0F, 10.0F}), .day = {.sun_dir = sun}, .shadow = true, .heights = {0.0F, 10.0F}};
        const std::vector<vec3f> places = {{0.0F, 40.0F, 0.0F}, {0.0F, 150.0F, 0.0F}, {0.0F, 300.0F, 0.0F}, {0.0F, 1'000.0F, 0.0F}, {200.0F, 300.0F, 0.0F}};
        for (const auto light : sunAt(stage, shot, places)) {
            EXPECT_NEAR(light, 1.0F, 1e-5F) << fmt::format("{}", sun);
        }
    }
}

// The usual mistake is a pattern of thin shadows on everything that the sun hits at an angle.
TEST(SunShadow, NoSurfaceShadesItself) {
    for (const f32 slope : {0.0F, 30.0F, 60.0F, 80.0F}) {
        for (const vec3f sun : {UP, vec3f{0.6F, 0.0F, 0.8F}, vec3f{0.5F, -0.5F, 0.7F}}) {
            Stage stage;
            stage.ground({}, glm::radians(slope));
            const Shot shot{.day = {.sun_dir = sun, .sky_power = 0.0F}, .shadow = true, .heights = {-100.0F, 20.0F}};
            Shot simple = shot;
            simple.shadow = false;
            const auto with = photograph(stage, shot);
            const auto without = photograph(stage, simple);
            f32 worst = 0.0F;
            for (usize i = 0; i < with.lit.size(); ++i) {
                worst = std::max(worst, without.lit[i].x - with.lit[i].x);
            }
            EXPECT_LT(worst, 0.005F) << "slope " << slope << fmt::format(", sun {}", sun);
        }
    }
}

TEST(SunShadow, ThereIsNoGapUnderAFoot) {
    Stage stage;
    stage.ground();
    stage.box({0.0F, 0.0F, 0.1F}, {0.15F, 0.3F, 0.1F});
    for (const f32 height : {0.5F, 1.0F, 2.0F}) {  // The sun is on the left.
        const Shot shot{.day = {.sun_dir = {-1.0F, 0.0F, height}}, .shadow = true};
        for (const f32 distance : {0.001F, 0.01F, 0.02F}) {
            EXPECT_LT(sunAt(stage, shot, {{0.15F + distance, 0.0F, 0.0F}}).front(), 0.1F) << distance << " away, height " << height;
        }
        const f32 end = 0.15F + (0.2F / height);
        EXPECT_NEAR(sunAt(stage, shot, {{end + 0.1F, 0.0F, 0.0F}}).front(), 1.0F, 1e-5F) << height;
    }
}

TEST(SunShadow, ThingsOutsideOfThePictureThrowTheirsIntoIt) {
    Stage stage;
    stage.ground();
    const vec3f tower{-60.0F, 0.0F, 20.0F};
    stage.box(tower, {1.0F, 6.0F, 1.0F});
    // From there down to the middle of the picture
    const Shot shot{.day = {.sun_dir = tower, .sky_power = 0.0F}, .shadow = true, .heights = {0.0F, 21.0F}};
    EXPECT_FALSE(Frustum{viewData(shot.camera, shot.view).view_proj}.intersects(Sphere{tower, 7.0F}));
    const auto photo = photograph(stage, shot);
    EXPECT_EQ(photo.at(photo.size / 2U).x, 0.0F);
    EXPECT_GT(photo.at(photo.pixelOf(shot, {0.0F, -8.0F, 0.0F})).x, 0.1F);
}
