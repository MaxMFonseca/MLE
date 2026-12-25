#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/component_wise.hpp>

#include "../../../TestUtils.h"
#include "kit/light/CascadeProbe.h"
#include "kit/light/CascadeSlice.h"
#include "kit/light/Cascades.h"
#include "kit/light/Metrics.h"
#include "kit/light/Scenes.h"
#include "mle/utils/RNG.h"

using namespace mle::light;

namespace {
constexpr f32 PI = glm::pi<f32>();
constexpr cascades::Settings MEDIUM{};

/// Each texel is one pixel and as large in the world as in a picture of 1080p, but there are fewer of them.
constexpr vec2u SMALL{160, 72};
constexpr Camera NEAR_CAMERA{.distance = 6.3F};
constexpr u32 GUARD = 24;

/// A picture, its cascades, and the light at places on the ground.
class Lit final {
  public:
    MLE_NO_COPY_MOVE(Lit)
    explicit Lit(const Scene& scene, const cascades::Settings& settings = MEDIUM, const View& view = View{NEAR_CAMERA, SMALL, GUARD}) :
        in_(renderInputs(scene, view)),
        algorithm_(settings) {
        algorithm_.render(in_, scene);
    }

    [[nodiscard]] vec3f at(vec3f pos, vec3f normal = {0.0F, 0.0F, 1.0F}) const {
        return irradianceAt(in_, {.pos = pos, .normal = normal}, [&](vec2u pixel) { return algorithm_.irradiance(pixel, normal); });
    }
    [[nodiscard]] f32 ground(vec2f at_ground) const { return at({at_ground, 0.0F}).r; }
    [[nodiscard]] const Cascades& algorithm() const { return algorithm_; }
    [[nodiscard]] const Inputs& in() const { return in_; }

  private:
    Inputs in_;
    Cascades algorithm_;
};

Glow lampAt(vec3f center) {
    return {.center = center, .half = vec3f{0.12F}, .intensity = vec3f{2.0F}};
}

/// Light of a lamp with an intensity of 2 on the ground.
f32 lampLight(vec3f lamp, vec2f at) {
    const vec3f to = lamp - vec3f{at, 0.0F};
    return 2.0F * to.z / std::pow(glm::length(to), 3.0F);
}

/// Irradiance / radiance of a flat shape with these corners. Lambert's formula.
f32 polygon(std::span<const vec3f> corners, vec3f pos, vec3f normal) {
    f32 sum = 0.0F;
    for (usize i = 0; i < corners.size(); ++i) {
        const vec3f a = glm::normalize(corners[i] - pos);
        const vec3f b = glm::normalize(corners[(i + 1) % corners.size()] - pos);
        sum += std::acos(glm::dot(a, b)) * glm::dot(glm::normalize(glm::cross(a, b)), normal);
    }
    return std::abs(0.5F * sum);
}

Object wall(f32 y, f32 half_width, f32 height, vec3f emission) {
    return {.center = {0.0F, y, 0.5F * height},
            .half = {half_width, 0.2F, 0.5F * height},
            .material = {.albedo = vec3f{0.0F}, .emission = emission, .occluder = Occluder::SOLID}};
}
}  // namespace

// All of a wall that is seen from the side is in the same direction. Rounding must not decide where it is.
TEST(Blocked, AsFarAwayAsTheFirstOfEqualEdges) {
    for (const f32 from : {-inf<f32>(), 0.2F}) {
        Blocked blocked;
        blocked.add({.from = from, .to = 0.5F, .near = 1.0F});
        blocked.add({.from = from, .to = 0.5003F, .near = 0.5F});
        const auto near = [&] { return from < 0.0F ? blocked.near() : blocked.floating()[0].near; };
        const auto to = [&] { return from < 0.0F ? blocked.horizon() : blocked.floating()[0].to; };
        EXPECT_EQ(near(), 1.0F);
        EXPECT_EQ(to(), 0.5003F);
        blocked.add({.from = from, .to = 0.6F, .near = 0.25F});
        EXPECT_EQ(near(), 0.25F);
        EXPECT_EQ(to(), 0.6F);
    }
}

TEST(Cascades, OpenGroundSeesTheWholeSky) {
    for (const GiQuality quality : {GiQuality::LOW, GiQuality::MEDIUM, GiQuality::HIGH}) {
        const Lit lit{unwrap(makeScene("furnace")), cascades::Settings::of(quality), View{NEAR_CAMERA, {112, 64}, 16}};
        for (u32 y = 0; y < 64; y += 3) {
            for (u32 x = 0; x < 112; x += 3) {
                const vec2u pixel = vec2u{x, y} + 16U;
                const vec3f light = lit.algorithm().irradiance(pixel, lit.in().normal[pixel]) / PI;
                ASSERT_NEAR(light.r, 1.0F, 0.02F) << x << " " << y;
                ASSERT_NEAR(light.b, 1.0F, 0.02F) << x << " " << y;
            }
        }
    }
}

TEST(Cascades, ALampFollowsTheInverseSquareLawAtEveryDistance) {
    // Along the way each cascade hands over to the next one. A light that is counted twice or not at all would be seen as a ring.
    const vec3f lamp{-4.0F, -1.0F, 1.0F};
    Scene scene;
    scene.glows.push_back(lampAt(lamp));
    const Lit lit{scene};
    for (u32 i = 5; i < 90; ++i) {
        const f32 distance = 0.1F * as<f32>(i);
        for (const vec2f way : {vec2f{1.0F, 0.0F}, vec2f{0.96F, 0.28F}}) {
            const vec2f at = vec2f{lamp} + (way * distance);
            ASSERT_NEAR(lit.ground(at) / lampLight(lamp, at), 1.0F, 0.06F) << distance;
        }
    }
}

TEST(Cascades, ManyIntervalsAreAsGoodAsOne) {
    // One cascade with very many rays that never hand over, and four that share the way.
    Scene scene;
    scene.sky = vec3f{0.2F};
    scene.glows.push_back(lampAt({-2.0F, 0.5F, 0.8F}));
    scene.add(wall(1.7F, 1.5F, 0.8F, vec3f{0.0F}));
    const Lit whole{scene, {.spacing = 3, .dirs = 48, .reach = 22.0F, .levels = 1}};
    const Lit split{scene};
    for (const vec2f at : {vec2f{-1.0F, 0.0F}, vec2f{0.5F, 0.9F}, vec2f{2.5F, -1.5F}, vec2f{3.0F, 2.0F}, vec2f{-3.0F, -1.0F}}) {
        ASSERT_NEAR(split.ground(at) / whole.ground(at), 1.0F, 0.06F) << at.x << " " << at.y;
    }
}

TEST(Cascades, ABlackWallTakesAPartOfTheSky) {
    constexpr f32 HEIGHT = 1.0F;
    Scene scene;
    scene.sky = vec3f{1.0F};
    scene.soil.albedo = vec3f{0.0F};
    scene.add(wall(1.2F, 100.0F, HEIGHT, vec3f{0.0F}));
    const Lit lit{scene};
    for (const f32 distance : {0.4F, 0.8F, 1.5F, 3.0F}) {
        const f32 truth = 0.5F * PI * (1.0F + (distance / std::hypot(distance, HEIGHT)));
        ASSERT_NEAR(lit.ground({0.3F, 1.0F - distance}) / truth, 1.0F, 0.03F) << distance;
    }
}

TEST(Cascades, AGlowingWallIsARectangle) {
    // Its foot can be anywhere in a texel, which makes it a bit too bright or too dark. On average it is right
    constexpr std::array FEET{1.0F, 1.03F, 1.06F, 1.09F};
    constexpr std::array PLACES{vec2f{0.0F, 0.4F}, vec2f{0.7F, 0.0F}, vec2f{-1.0F, -1.0F}, vec2f{2.0F, -1.5F}};
    std::array<f32, PLACES.size()> average{};
    for (const f32 foot : FEET) {
        Scene scene;
        scene.add(wall(foot + 0.2F, 1.5F, 1.0F, vec3f{3.0F}));
        const Lit lit{scene};
        const std::array corners{vec3f{-1.5F, foot, 0.0F}, vec3f{1.5F, foot, 0.0F}, vec3f{1.5F, foot, 1.0F}, vec3f{-1.5F, foot, 1.0F}};
        for (usize i = 0; i < PLACES.size(); ++i) {
            const f32 ratio = lit.ground(PLACES[i]) / (3.0F * polygon(corners, {PLACES[i], 0.0F}, {0.0F, 0.0F, 1.0F}));
            EXPECT_NEAR(ratio, 1.0F, 0.14F) << foot << " " << PLACES[i].x;
            average[i] += ratio / as<f32>(FEET.size());
        }
    }
    for (const f32 one : average) {
        EXPECT_NEAR(one, 1.0F, 0.07F);
    }
}

TEST(Cascades, NoLightGetsThroughAWall) {
    const vec3f lamp{0.0F, -0.8F, 0.5F};
    Scene scene;
    scene.glows.push_back(lampAt(lamp));
    scene.add(wall(0.4F, 100.0F, 1.5F, vec3f{0.0F}));
    const Lit lit{scene};
    // Places behind the wall that the camera sees over it
    for (const vec2f at : {vec2f{0.0F, 1.4F}, vec2f{0.0F, 2.5F}, vec2f{1.5F, 1.6F}, vec2f{-3.0F, 2.0F}}) {
        ASSERT_LT(lit.ground(at), 0.02F * lampLight(lamp, at)) << at.x << " " << at.y;
    }
    EXPECT_GT(lit.ground({0.5F, -1.0F}), 0.9F * lampLight(lamp, {0.5F, -1.0F})) << "in front of it";
}

TEST(Cascades, LightPassesBelowThingsThatFloat) {
    const vec3f lamp{-1.5F, 0.0F, 0.4F};
    Scene scene;
    scene.glows.push_back(lampAt(lamp));
    scene.add({.center = {0.0F, 0.0F, 1.6F}, .half = {0.5F, 0.5F, 0.15F}, .material = {.albedo = vec3f{0.0F}, .occluder = Occluder::THIN}});
    const Lit lit{scene};
    const vec2f at{1.5F, -0.3F};
    EXPECT_NEAR(lit.ground(at) / lampLight(lamp, at), 1.0F, 0.08F);
}

TEST(Cascades, ALampThatMovesKeepsItsLight) {
    // By a few texels each time, inside of the picture and across its border, where the list of lights takes over.
    struct Way {
        f32 from;
        vec2f at;
        GiQuality quality;
        u32 steps;
    };
    const f32 border = 0.5F * as<f32>(SMALL.x + (2 * GUARD)) / View{NEAR_CAMERA, SMALL}.pixelsPerUnit();
    for (const auto& [from, at, quality, steps] :
         {Way{1.0F, {-0.4F, -0.3F}, GiQuality::LOW, 5}, Way{border - 0.95F, {border - 4.6F, 0.1F}, GiQuality::MEDIUM, 4}}) {
        f32 last = 0.0F;
        for (u32 i = 0; i < steps; ++i) {
            const vec3f lamp{from + (0.25F * as<f32>(i)), 0.0F, 0.7F};
            Scene scene;
            scene.glows.push_back(lampAt(lamp));
            const f32 ratio = Lit{scene, cascades::Settings::of(quality)}.ground(at) / lampLight(lamp, at);
            ASSERT_NEAR(ratio, 1.0F, 0.05F) << lamp.x;
            if (i > 0) {
                ASSERT_NEAR(ratio, last, 0.045F) << "a jump at " << lamp.x;
            }
            last = ratio;
        }
    }
}

TEST(Cascades, NothingChangesWhenOnlyTheCameraMoves) {
    Scene scene;
    scene.sky = vec3f{0.1F};
    scene.glows.push_back(lampAt({-0.9F, 0.3F, 0.6F}));
    scene.add(wall(0.9F, 0.8F, 0.8F, vec3f{0.0F}));
    // Texels of two pixels, and steps of one
    const auto view = [](u32 step) {
        Camera camera{.distance = 12.0F};
        const f32 pixel = 1.0F / View{camera, {144, 405}}.pixelsPerUnit();
        camera.target = vec3f{1.0F, 0.6F, 0.0F} * (pixel * as<f32>(step));
        return View{camera, {144, 405}, 0};
    };
    const std::array places{vec2f{0.0F, 0.0F}, vec2f{0.6F, 0.4F}, vec2f{-0.4F, -0.8F}, vec2f{1.6F, 0.8F}, vec2f{0.2F, 1.9F}, vec2f{-1.2F, 1.1F}};
    std::array<f32, places.size()> last{};
    for (u32 step = 0; step < 3; ++step) {
        const Lit lit{scene, MEDIUM, view(step)};
        ASSERT_EQ(lit.algorithm().pictures().layout().texel, 2);
        for (usize i = 0; i < places.size(); ++i) {
            const f32 light = lit.ground(places[i]);
            if (step > 0) {
                EXPECT_NEAR(light / last[i], 1.0F, 0.02F) << places[i].x << " " << places[i].y << " step " << step;
            }
            last[i] = light;
        }
    }
}

TEST(Cascades, SmallPicturesDescribeTheSurfaces) {
    Scene scene;
    scene.add(wall(0.5F, 1.5F, 1.0F, vec3f{2.0F, 1.0F, 0.0F}));
    scene.glows.push_back(lampAt({-2.0F, -1.0F, 0.5F}));
    const Lit lit{scene};
    const CascadePictures& pictures = lit.algorithm().pictures();
    f32 light = 0.0F;
    u32 walls = 0;
    for (u32 y = 0; y < pictures.layout().size.y; ++y) {
        for (u32 x = 0; x < pictures.layout().size.x; ++x) {
            const vec2u texel{x, y};
            const vec2u pixel = pictures.pixelOf(texel);
            const vec2f middle = vec2f{texel} + 0.5F;
            ASSERT_NEAR(pictures.invDepth(texel, middle, pictures.ray(middle).z) * lit.in().depth[pixel], 1.0F, 1e-3F) << x << " " << y;
            const auto& surface = pictures.surface()[texel];
            ASSERT_EQ(surface.ground, lit.in().depth[pixel] == lit.in().ground[pixel]);
            ASSERT_EQ(surface.emission, surface.ground ? vec3f{0.0F} : vec3f(2.0F, 1.0F, 0.0F));
            walls += surface.ground ? 0 : 1;
            light += brightness(pictures.air(0)[texel].light);
        }
    }
    EXPECT_GT(walls, 500);

    // The mips keep all light, and where it comes from
    const auto& mip = pictures.air(3);
    f32 light_in_mip = 0.0F;
    vec3f place{0.0F};
    for (const auto& air : mip.pixels()) {
        light_in_mip += 64.0F * brightness(air.light);
        place += 64.0F * vec3f{air.at * cascades::AIR_TEXELS, air.height * cascades::AIR_UNITS};
    }
    EXPECT_NEAR(light_in_mip / light, 1.0F, 0.02F);
    const vec3f lamp = lit.in().view.project({-2.0F, -1.0F, 0.5F});
    EXPECT_NEAR(place.x / light, lamp.x - (0.5F * as<f32>(pictures.layout().size.x)), 0.3F);
    EXPECT_NEAR(place.y / light, lamp.y - (0.5F * as<f32>(pictures.layout().size.y)), 0.3F);
    EXPECT_NEAR(place.z / light, 0.5F, 0.02F);
}

TEST(Cascades, TheLongSideOfAWallIsOpenBehindIt) {
    // Its top is 0.4 deep and the camera sees it from the front, so what it hides is the height at which its far edge is seen from there.
    Scene scene;
    scene.add(wall(0.0F, 1.5F, 2.0F, vec3f{0.0F}));
    const Lit lit{scene};
    const CascadePictures& pictures = lit.algorithm().pictures();
    const vec2f front{lit.in().view.project({0.1F, -0.15F, 2.0F})};
    const vec2f place = pictures.layout().toTexels(front);
    const vec3f ray = pictures.ray(place);
    const f32 depth = 0.35F * -ray.z / glm::length(vec2f{ray});
    EXPECT_NEAR(pictures.solid()[vec2u{place}].thick, depth, 0.35F);
    EXPECT_EQ(pictures.solid()[vec2u{pictures.layout().toTexels(vec2f{lit.in().view.project({0.0F, -1.0F, 0.0F})})}].thick, inf<f32>()) << "ground";
}

TEST(Cascades, AFlatTopEndsWhereItEndsAlsoFromFarAway) {
    // From there one texel is more of the top than the largest gap in a thing
    Scene scene;
    scene.add({.center = {0.0F, 17.0F, 1.0F}, .half = {6.0F, 1.0F, 1.0F}, .material = {.occluder = Occluder::SOLID}});
    const Lit lit{scene, MEDIUM, View{{.pitch = 0.95F, .distance = 40.0F}, {480, 270}}};
    const CascadePictures& pictures = lit.algorithm().pictures();
    u32 found = 0;
    for (i32 i = 0; i < 17 * 14; ++i) {
        const vec2f place{-4.0F + (0.5F * as<f32>(i % 17)), 16.4F + (0.1F * as<f32>(i / 17))};
        const vec2u texel{pictures.layout().toTexels(vec2f{lit.in().view.project({place, 2.0F})})};
        const vec3f from = lit.in().position(pictures.pixelOf(texel));
        const vec3f ray = pictures.ray(vec2f{texel} + 0.5F);
        const f32 truth = (18.0F - from.y) * -ray.z / ray.y;
        if (truth > 0.0F && truth < 1.8F) {
            ASSERT_NEAR(pictures.solid()[texel].thick, truth, 0.2F) << place.x << " " << place.y;
            ++found;
        }
    }
    EXPECT_GT(found, 50);
}

TEST(Cascades, ABlindingLightIsStillANumber) {
    // In the corner of a wide picture, where places are large numbers too
    Scene scene;
    const View view{{}, {640, 270}, 16};
    const vec3f through = view.ray({40.0F, 24.0F});
    const vec3f lamp = view.eye() + (through * ((0.5F - view.eye().z) / through.z));
    scene.glows.push_back({.center = lamp, .half = vec3f{0.12F}, .intensity = vec3f{4e5F}});
    const Lit lit{scene, MEDIUM, view};
    const vec3f light = lit.at({lamp.x + 0.5F, lamp.y - 0.5F, 0.0F});
    EXPECT_TRUE(std::isfinite(light.r) && light.r > 20.0F) << light.r;
    for (u32 mip = 0; mip < cascades::AIR_MIPS; ++mip) {
        for (const auto& air : lit.algorithm().pictures().air(mip).pixels()) {
            ASSERT_TRUE(std::isfinite(air.light.r) && std::isfinite(air.height) && std::isfinite(air.at.x) && std::isfinite(air.at.y)) << mip;
        }
    }
}

TEST(Cascades, ALightInTheProbeItselfIsStillANumber) {
    CascadeProbe::LightSum sum;
    sum.add({.energy = vec3f{1.0F}, .at = {0.0F, 0.0F}, .height = 1.0F, .spread = 0.5F});
    const Cascades::Light light = sum.average(0.0F);
    EXPECT_NEAR(light.energy.r, 0.5F, 1e-3F);
    EXPECT_NEAR(light.height, 1.0F, 1e-3F);
    EXPECT_NEAR(light.spread, 0.5F, 0.02F);
}

TEST(Cascades, WholeScenesHaveTheRightLight) {
    // Against rays through the real world. Each limit is a third above what it is now
    struct Case {
        std::string_view scene;
        Camera camera;
        vec2u visible;
        u32 texel;
        f32 mean, p99;
    };
    for (const auto& [name, camera, visible, texel, mean, p99] : {
             Case{"yard", {}, {480, 270}, 1, 0.0076F, 0.077F},
             Case{"room", {}, {480, 270}, 1, 0.017F, 0.16F},
             Case{"seed1006", {.pitch = 0.95F}, {480, 270}, 1, 0.059F, 0.36F},
             Case{"enemies", {}, {480, 1080}, 4, 0.054F, 0.285F},
         }) {
        const Scene scene = unwrap(makeScene(name));
        const Lit lit{scene, MEDIUM, View{camera, visible, 16 * texel}};
        ASSERT_EQ(lit.algorithm().pictures().layout().texel, texel);
        RNG rng{7};
        std::vector<vec3f> results;
        std::vector<vec3f> truth;
        while (results.size() < 120) {
            const vec2u pixel = vec2u{rng.rngu(0, visible.x - 1), rng.rngu(0, visible.y - 1)} + lit.in().view.guard();
            if (lit.in().occluder[pixel] != Occluder::NONE) {
                const Place place{.pos = lit.in().position(pixel), .normal = lit.in().normal[pixel]};
                results.push_back(lit.algorithm().irradiance(pixel, place.normal));
                truth.push_back(worldIrradiance(scene, place, {.sky = 1024, .light = 64}).light[0]);
            }
        }
        const Errors errors = compare(results, truth);
        EXPECT_LT(errors.mean, mean) << name;
        EXPECT_LT(errors.p99, p99) << name;
        EXPECT_LT(std::abs(errors.bias), 0.02F) << name;
    }
}

TEST(Cascades, WhatBlocksLightIsARangeOfDirections) {
    Blocked blocked;
    const auto open_in = [&](f32 lo, f32 hi) {
        std::vector<vec2f> ret;
        blocked.open(lo, hi, [&](f32 from, f32 to) { ret.emplace_back(from, to); });
        return ret;
    };
    EXPECT_EQ(blocked.openShare(-1.0F, 1.0F), 1.0F);
    blocked.add({.from = -inf<f32>(), .to = 0.0F, .near = 0.5F});
    blocked.add({.from = 1.0F, .to = 2.0F, .near = 0.4F});
    blocked.add({.from = 3.0F, .to = 4.0F, .near = 0.3F});
    EXPECT_EQ(blocked.horizon(), 0.0F);
    EXPECT_EQ(blocked.near(), 0.5F);
    EXPECT_EQ(open_in(-5.0F, 5.0F), (std::vector{vec2f{0.0F, 1.0F}, vec2f{2.0F, 3.0F}, vec2f{4.0F, 5.0F}}));
    EXPECT_NEAR(blocked.openShare(-5.0F, 5.0F), 0.3F, 1e-6F);

    blocked.add({.from = 1.9F, .to = 3.1F, .near = 0.2F});  // Fills the gap between them
    EXPECT_EQ(open_in(-5.0F, 5.0F), (std::vector{vec2f{0.0F, 1.0F}, vec2f{4.0F, 5.0F}}));
    blocked.add({.from = -1.0F, .to = 1.5F, .near = 0.1F});  // And now all of it stands on the ground
    EXPECT_EQ(blocked.horizon(), 4.0F);
    EXPECT_EQ(open_in(-5.0F, 5.0F), (std::vector{vec2f{4.0F, 5.0F}}));
}

TEST(Cascades, OneSliceAfterTheOtherIsTheWholeSky) {
    const View view{NEAR_CAMERA, SMALL};
    const vec3f through = view.ray({80.5F, 45.5F});
    const f32 depth = -view.eye().z / through.z;
    const vec3f pos = view.eye() + (through * depth);
    constexpr u32 DIRS = 32;
    const vec3f normal{0.0F, 0.0F, 1.0F};
    ProbeLight whole{normal, 2.0F * PI / as<f32>(DIRS)};
    ProbeLight parts{normal, 2.0F * PI / as<f32>(DIRS)};
    for (u32 d = 0; d < DIRS; ++d) {
        const Slice s{view, pos, through, depth, (as<f32>(d) + 0.5F) / as<f32>(DIRS), 1.0F};
        whole.addRange(s, -inf<f32>(), inf<f32>(), vec3f{1.0F});
        for (const auto& [lo, hi] : {std::pair{-inf<f32>(), 0.0F}, std::pair{0.0F, 0.7F}, std::pair{0.7F, 5.0F}, std::pair{5.0F, inf<f32>()}}) {
            parts.addRange(s, lo, hi, vec3f{1.0F});
        }
    }
    const auto light = [&](const ProbeLight& probe, vec3f n) { return glm::dot(probe.colors()[0], vec4f{n, 1.0F}); };
    EXPECT_NEAR(light(whole, normal), PI, 0.02F);
    EXPECT_NEAR(light(parts, normal), light(whole, normal), 1e-3F);
    // A normal that leans by 30 degrees sees a part of the ground, which is black here
    const vec3f leaned{0.5F, 0.0F, std::sqrt(0.75F)};
    EXPECT_NEAR(light(whole, leaned) / (PI * 0.5F * (1.0F + leaned.z)), 1.0F, 0.04F);
}

TEST(Cascades, ASliceKnowsWhereThingsAreSeen) {
    const View view{NEAR_CAMERA, SMALL};
    const vec3f through = view.ray({40.5F, 20.5F});
    const f32 depth = -view.eye().z / through.z;
    const vec3f pos = view.eye() + (through * depth);
    for (const f32 turn : {0.05F, 0.3F, 0.55F, 0.9F}) {
        const Slice s{view, pos, through, depth, turn, 1.0F};
        const vec3f thing = pos + (s.side * 1.3F) + (s.to_camera * 0.4F);
        const vec3f seen = view.project(thing);
        const f32 texels = glm::length(vec2f{seen} - vec2f{40.5F, 20.5F});
        EXPECT_NEAR(s.at(texels, 1.0F / seen.z), 0.4F / 1.3F, 2e-3F) << turn;
        EXPECT_NEAR(s.heightAt(texels, 0.4F / 1.3F), thing.z - pos.z, 5e-3F) << turn;
        EXPECT_NEAR(s.texelsTo(1.0F / 1.3F, 0.4F / 1.3F), texels, 0.05F) << turn;
    }
}

TEST(Cascades, NumbersAreAsExactAsOnTheCard) {
    EXPECT_EQ(halfFloat(1.0F), 1.0F);
    EXPECT_EQ(halfFloat(1.0F + (1.0F / 1024.0F)), 1.0F + (1.0F / 1024.0F));
    EXPECT_NE(halfFloat(1.0F + (1.0F / 4096.0F)), 1.0F + (1.0F / 4096.0F));
    EXPECT_EQ(halfFloat(-inf<f32>()), -inf<f32>());
    EXPECT_EQ(packedColor({1.0F + (1.0F / 64.0F), 1.0F + (1.0F / 128.0F), 1.0F + (1.0F / 64.0F)}), vec3f(1.0F + (1.0F / 64.0F), 1.0F, 1.0F));
    EXPECT_EQ(packedColor({-1.0F, 0.0F, 1e9F}).r, 0.0F) << "it has no sign";
    EXPECT_EQ(packedColor(vec3f{1e9F}), vec3f(65024.0F, 65024.0F, 64512.0F)) << "the largest numbers";
}
