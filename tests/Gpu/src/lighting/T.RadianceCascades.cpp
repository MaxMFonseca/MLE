#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtx/component_wise.hpp>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "Stage.h"
#include "kit/card/CardInputs.h"
#include "kit/light/Metrics.h"
#include "kit/light/Scenes.h"
#include "mle/lighting/RadianceCascades.h"
#include "mle/utils/RNG.h"

// What the shaders find against formulas, and against rays through the whole world, which are exact and slow.

namespace {
constexpr f32 PI = glm::pi<f32>();
constexpr u32 GUARD = 24;
constexpr vec2u VISIBLE{160, 72};
/// Each texel is one pixel and as large in the world as in a picture of 1080p, but there are fewer of them.
const light::View SMALL{{.distance = 6.3F}, VISIBLE, GUARD};
const light::View FLAT{{.pitch = 0.95F}, {480, 270}, 16};
/// Texels of two pixels, a grid that sticks to ground which has moved, and a camera that looks flat
const light::View MOVED{{.target = {0.37F, -0.21F, 0.0F}, .pitch = 0.9F, .distance = 14.0F}, {203, 410}, 32};

/// For pictures one after the other. Another picture between two of them, and the second one remembers nothing.
struct Memory {
    GraphCache cache;
    std::optional<mat4f> view_proj;
};
/// A picture, and its indirect light
class Indirect final {
  public:
    explicit Indirect(const light::Scene& scene, const light::View& view = SMALL, GiQuality quality = GiQuality::MEDIUM) :
        Indirect(light::renderInputs(scene, view), scene, quality) {}
    Indirect(light::Inputs in, const light::Scene& scene, GiQuality quality = GiQuality::MEDIUM, std::span<const GlowingLight> glows = {},
             Memory* memory = nullptr) :
        in_(std::move(in)) {
        const light::CardInputs inputs{in_, scene};
        EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
        const RadianceCascades cascades{quality};
        GraphCache cache;
        Pixels light;
        const auto point = runGraph(memory != nullptr ? memory->cache : cache, [&](Graph& g) {
            auto given = inputs.import(g);
            given.glows = glows;
            if (memory != nullptr) {
                given.last_view_proj = std::exchange(memory->view_proj, given.view.view_proj);
                given.dt = 1.0F / 60.0F;
            }
            light = {g, cascades.draw(g, given).value().light};
        });
        light_ = light.read(point);
    }

    [[nodiscard]] const light::Inputs& in() const { return in_; }
    /// Irradiance. With the guard band, like everything in the inputs
    [[nodiscard]] vec3f at(vec2u pixel) const { return vec3f{light_[(as<usize>(pixel.y) * in_.view.extent().x) + pixel.x]} * PI; }
    [[nodiscard]] f32 ground(vec2f place) const { return on({place, 0.0F}); }
    /// The same on something flat
    [[nodiscard]] f32 on(vec3f place) const {
        return light::irradianceAt(in_, {.pos = place}, [this](vec2u pixel) { return at(pixel); }).r;
    }
    /// fn(pixel) for all that somebody sees
    void each(const auto& fn) const {
        const vec2u size = in_.view.visible();
        for (u32 i = 0; i < size.x * size.y; ++i) {
            fn(vec2u{i % size.x, i / size.x} + in_.view.guard());
        }
    }

  private:
    light::Inputs in_;
    std::vector<vec4f> light_;
};

light::Glow lampAt(vec3f center) {
    return {.center = center, .half = vec3f{0.12F}, .intensity = vec3f{2.0F}};
}
/// Light of this lamp on the ground
f32 lampLight(vec3f lamp, vec2f at) {
    const vec3f to = lamp - vec3f{at, 0.0F};
    return 2.0F * to.z / std::pow(glm::length(to), 3.0F);
}

vec3f exact(const light::Scene& scene, const light::Place& place) {
    return light::worldIrradiance(scene, place, {.sky = 1024, .light = 64});
}

/// Irradiance / radiance of a flat shape with these corners, for a place on the ground. Lambert's formula.
f32 polygon(std::span<const vec3f> corners, vec2f place) {
    f32 sum = 0.0F;
    for (usize i = 0; i < corners.size(); ++i) {
        const vec3f a = glm::normalize(corners[i] - vec3f{place, 0.0F});
        const vec3f b = glm::normalize(corners[(i + 1) % corners.size()] - vec3f{place, 0.0F});
        sum += std::acos(glm::dot(a, b)) * glm::normalize(glm::cross(a, b)).z;
    }
    return std::abs(0.5F * sum);
}

light::Object wall(f32 y, f32 half_width, f32 height, vec3f emission = {}) {
    return {.center = {0.0F, y, 0.5F * height}, .half = {half_width, 0.2F, 0.5F * height}, .material = {.albedo = vec3f{0.0F}, .emission = emission}};
}
}  // namespace

TEST(RadianceCascades, OpenGroundSeesTheWholeSky) {
    for (const GiQuality quality : {GiQuality::LOW, GiQuality::MEDIUM, GiQuality::HIGH, GiQuality::ULTRA}) {
        const Indirect lit{unwrap(light::makeScene("furnace")), SMALL, quality};
        lit.each([&](vec2u pixel) { ASSERT_LT(glm::compMax(glm::abs((lit.at(pixel) / PI) - 1.0F)), 0.02F) << pixel.x << ", " << pixel.y; });
    }
}

// Along the way each cascade hands over to the next one. A light that is counted twice or not at all would be seen as a ring.
TEST(RadianceCascades, ALampFollowsTheInverseSquareLawAtEveryDistance) {
    const vec3f lamp{-4.0F, -1.0F, 1.0F};
    light::Scene scene;
    scene.glows.push_back(lampAt(lamp));
    const Indirect lit{scene};
    for (u32 i = 5; i < 90; ++i) {
        for (const vec2f way : {vec2f{1.0F, 0.0F}, vec2f{0.96F, 0.28F}}) {
            const vec2f at = vec2f{lamp} + (way * 0.1F * as<f32>(i));
            ASSERT_NEAR(lit.ground(at) / lampLight(lamp, at), 1.0F, 0.06F) << 0.1F * as<f32>(i);
        }
    }
}

// A flash of magic lights its surroundings like a thing that glows.
TEST(RadianceCascades, ABallOfLightIsLikeALamp) {
    const vec3f lamp{-4.0F, -1.0F, 1.0F};
    light::Scene scene;
    for (const f32 size : {0.02F, 0.12F, 0.3F}) {
        const std::array glows{GlowingLight{.center = lamp, .half_width = size, .half_height = size, .intensity = vec3f{2.0F}},
                               GlowingLight{.center = {std::nanf(""), 0.0F, 0.0F}, .intensity = vec3f{2.0F}}};
        const Indirect lit{light::renderInputs(scene, SMALL), scene, GiQuality::MEDIUM, glows};
        for (u32 i = 8; i < 90; ++i) {
            const vec2f at = vec2f{lamp} + (vec2f{0.96F, 0.28F} * 0.1F * as<f32>(i));
            EXPECT_NEAR(lit.ground(at) / lampLight(lamp, at), 1.0F, 0.12F) << size << " " << 0.1F * as<f32>(i);
        }
    }
    // Together with other air that glows, both add up.
    scene.glows.push_back(lampAt({3.0F, 1.0F, 1.0F}));
    const std::array glows{GlowingLight{.center = lamp, .half_width = 0.12F, .half_height = 0.12F, .intensity = vec3f{2.0F}}};
    const Indirect both{light::renderInputs(scene, SMALL), scene, GiQuality::MEDIUM, glows};
    for (const f32 x : {-3.0F, 0.0F, 2.0F}) {
        ASSERT_NEAR(both.ground({x, -0.5F}) / (lampLight(lamp, {x, -0.5F}) + lampLight({3.0F, 1.0F, 1.0F}, {x, -0.5F})), 1.0F, 0.12F) << x;
    }
}

TEST(RadianceCascades, ABlackWallTakesAPartOfTheSky) {
    light::Scene scene;
    scene.sky = vec3f{1.0F};
    scene.soil.albedo = vec3f{0.0F};
    scene.add(wall(1.2F, 100.0F, 1.0F));
    const Indirect lit{scene};
    for (const f32 distance : {0.4F, 0.8F, 1.5F, 3.0F}) {
        const f32 truth = 0.5F * PI * (1.0F + (distance / std::hypot(distance, 1.0F)));
        ASSERT_NEAR(lit.ground({0.3F, 1.0F - distance}) / truth, 1.0F, 0.03F) << distance;
    }
}

// All that glows is a cloud of small lights, so a flat thing sends about as much to the side as to the front.
TEST(RadianceCascades, AGlowingWallIsAboutARectangle) {
    for (const f32 half : {0.3F, 1.5F}) {
        for (const f32 height : {0.25F, 0.5F, 1.0F, 2.0F}) {
            light::Scene scene;
            scene.add(wall(1.2F, half, height, vec3f{3.0F}));
            const Indirect lit{scene};
            const std::array corners{vec3f{-half, 1.0F, 0.0F}, vec3f{half, 1.0F, 0.0F}, vec3f{half, 1.0F, height}, vec3f{-half, 1.0F, height}};
            for (const f32 y : {0.6F, 0.2F, -0.5F, -1.5F}) {
                EXPECT_NEAR(lit.ground({0.0F, y}) / (3.0F * polygon(corners, {0.0F, y})), 0.9F, 0.4F) << half << " x " << height << " at " << y;
            }
        }
    }
}

TEST(RadianceCascades, AGlowingWallIsTheSameAnywhereInATexel) {
    constexpr std::array PLACES{vec2f{0.0F, 0.4F}, vec2f{0.7F, 0.0F}, vec2f{-1.0F, -1.0F}, vec2f{2.0F, -1.5F}};
    std::array<f32, PLACES.size()> low{};
    std::array<f32, PLACES.size()> high{};
    low.fill(inf<f32>());
    for (const f32 foot : {1.0F, 1.03F, 1.06F, 1.09F}) {
        light::Scene scene;
        scene.add(wall(foot + 0.2F, 1.5F, 1.0F, vec3f{3.0F}));
        const Indirect lit{scene};
        const std::array corners{vec3f{-1.5F, foot, 0.0F}, vec3f{1.5F, foot, 0.0F}, vec3f{1.5F, foot, 1.0F}, vec3f{-1.5F, foot, 1.0F}};
        for (usize i = 0; i < PLACES.size(); ++i) {
            const f32 ratio = lit.ground(PLACES[i]) / (3.0F * polygon(corners, PLACES[i]));
            low[i] = std::min(low[i], ratio);
            high[i] = std::max(high[i], ratio);
        }
    }
    for (usize i = 0; i < PLACES.size(); ++i) {
        EXPECT_LT(high[i], 1.09F * low[i]) << "from " << low[i] << " to " << high[i] << " at " << PLACES[i].x << ", " << PLACES[i].y;
    }
}

TEST(RadianceCascades, NoLightGetsThroughAWall) {
    const vec3f lamp{0.0F, -0.8F, 0.5F};
    light::Scene scene;
    scene.glows.push_back(lampAt(lamp));
    scene.add(wall(0.4F, 100.0F, 1.5F));
    const Indirect lit{scene};
    // Places behind the wall that the camera sees over it
    for (const vec2f at : {vec2f{0.0F, 1.4F}, vec2f{0.0F, 2.5F}, vec2f{1.5F, 1.6F}, vec2f{-3.0F, 2.0F}}) {
        ASSERT_LT(lit.ground(at), 0.02F * lampLight(lamp, at)) << at.x << " " << at.y;
    }
    EXPECT_GT(lit.ground({0.5F, -1.0F}), 0.9F * lampLight(lamp, {0.5F, -1.0F})) << "in front of it";
}

TEST(RadianceCascades, LightPassesBelowThingsThatFloat) {
    const vec3f lamp{-1.5F, 0.0F, 0.4F};
    light::Scene scene;
    scene.glows.push_back(lampAt(lamp));
    scene.add({.center = {0.0F, 0.0F, 1.6F}, .half = {0.5F, 0.5F, 0.15F}, .material = {.albedo = vec3f{0.0F}, .occluder = light::Occluder::THIN}});
    const vec2f at{1.5F, -0.3F};
    EXPECT_NEAR(Indirect{scene}.ground(at) / lampLight(lamp, at), 1.0F, 0.08F);
}

// Probes don't know the bumps of a surface.
TEST(RadianceCascades, ANormalThatLeansSeesLessOfTheSky) {
    light::Scene scene;
    scene.sky = vec3f{1.0F};
    scene.soil.albedo = vec3f{0.0F};
    auto in = light::renderInputs(scene, SMALL);
    in.normal = light::Picture{SMALL.extent(), vec3f{0.5F, 0.0F, std::sqrt(0.75F)}};
    const Indirect lit{std::move(in), scene};
    lit.each([&](vec2u pixel) { ASSERT_NEAR(lit.at(pixel).r / PI, 0.5F * (1.0F + std::sqrt(0.75F)), 0.02F) << pixel.x << ", " << pixel.y; });
}

TEST(RadianceCascades, ALampThatMovesKeepsItsLight) {
    // By a few texels each time, inside of the picture and across its border, where the list of lights takes over.
    struct Way {
        f32 from;
        vec2f at;
        GiQuality quality;
        u32 steps;
    };
    const f32 border = 0.5F * as<f32>(SMALL.extent().x) / SMALL.pixelsPerUnit();
    for (const auto& [from, at, quality, steps] :
         {Way{1.0F, {-0.4F, -0.3F}, GiQuality::LOW, 5}, Way{border - 0.95F, {border - 4.6F, 0.1F}, GiQuality::MEDIUM, 4}}) {
        f32 last = 1.0F;
        for (u32 i = 0; i < steps; ++i) {
            const vec3f lamp{from + (0.25F * as<f32>(i)), 0.0F, 0.7F};
            light::Scene scene;
            scene.glows.push_back(lampAt(lamp));
            const f32 ratio = Indirect{scene, SMALL, quality}.ground(at) / lampLight(lamp, at);
            ASSERT_NEAR(ratio, 1.0F, 0.05F) << lamp.x;
            ASSERT_NEAR(ratio, last, 0.045F) << "a jump at " << lamp.x;
            last = ratio;
        }
    }
}

// Texels of two pixels, and steps of one
TEST(RadianceCascades, NothingChangesWhenOnlyTheCameraMoves) {
    light::Scene scene;
    scene.sky = vec3f{0.1F};
    scene.glows.push_back(lampAt({-0.9F, 0.3F, 0.6F}));
    scene.add(wall(0.9F, 0.8F, 0.8F));
    constexpr std::array PLACES{vec2f{0.0F, 0.0F}, vec2f{0.6F, 0.4F}, vec2f{-0.4F, -0.8F}, vec2f{1.6F, 0.8F}, vec2f{0.2F, 1.9F}, vec2f{-1.2F, 1.1F}};
    std::array<f32, PLACES.size()> last{};
    for (u32 step = 0; step < 3; ++step) {
        light::Camera camera{.distance = 12.0F};
        const f32 pixel = 1.0F / light::View{camera, {144, 405}}.pixelsPerUnit();
        camera.target = vec3f{1.0F, 0.6F, 0.0F} * (pixel * as<f32>(step));
        const Indirect lit{scene, light::View{camera, {144, 405}}};
        for (usize i = 0; i < PLACES.size(); ++i) {
            const f32 light = lit.ground(PLACES[i]);
            EXPECT_TRUE(step == 0 || std::abs((light / last[i]) - 1.0F) < 0.02F)
                << light << " after " << last[i] << " at " << PLACES[i].x << ", " << PLACES[i].y;
            last[i] = light;
        }
    }
}

namespace {
/// Many small things of different heights, next to each other: the probes are on others of them in each picture.
light::Scene heap(std::vector<vec3f>& tops) {
    light::Scene ret;
    ret.sky = vec3f{0.1F};
    ret.glows.push_back(lampAt({-0.7F, 0.2F, 0.9F}));
    RNG rng{7};
    for (u32 i = 0; i < 49; ++i) {
        const f32 height = rng.rngf(0.1F, 0.6F);
        const vec3f top{(vec2f{vec2u{i % 7, i / 7}} * 0.17F) - 0.5F, height};
        const f32 turn = rng.rngf(0.0F, 1.5F);
        ret.add({.center = {top.x, top.y, 0.5F * height}, .half = {0.08F, 0.08F, 0.5F * height}, .facing = {std::cos(turn), std::sin(turn)}});
        tops.push_back(top);
    }
    return ret;
}
light::View moved(u32 step) {
    light::Camera camera{.distance = 6.3F};
    camera.target = vec3f{0.017F, 0.011F, 0.0F} * as<f32>(step);
    return {camera, VISIBLE, GUARD};
}
}  // namespace

TEST(RadianceCascades, SmallThingsDontFlickerWithAMemory) {
    std::vector<vec3f> tops;
    const auto scene = heap(tops);
    // How far each picture is from the middle between the ones before and after it
    const auto flicker = [&](Memory* memory) {
        std::array<std::vector<f32>, 2> before;
        f64 ret = 0.0;
        for (u32 step = 0; step < 24; ++step) {
            const Indirect lit{light::renderInputs(scene, moved(step)), scene, GiQuality::MEDIUM, {}, memory};
            std::vector<f32> now;
            std::ranges::transform(tops, std::back_inserter(now), [&](vec3f top) { return lit.on(top); });
            for (usize i = 0; step > 5 && i < tops.size(); ++i) {
                ret += std::abs(before[1][i] - (0.5F * (now[i] + before[0][i]))) / before[1][i];
            }
            before[0] = std::exchange(before[1], std::move(now));
        }
        return ret;
    };
    Memory memory;
    const f64 without = flicker(nullptr);
    const f64 with = flicker(&memory);
    EXPECT_LT(with, 0.35 * without) << with << " and " << without;
}

// On things that small one picture is often far off. The average of many of them is not worse.
TEST(RadianceCascades, WithAMemoryTheLightIsStillRight) {
    std::vector<vec3f> tops;
    const auto scene = heap(tops);
    const auto wrong = [&](Memory* memory) {
        f64 ret = 0.0;
        for (u32 step = 0; step < 16; ++step) {
            const Indirect lit{light::renderInputs(scene, moved(step)), scene, GiQuality::MEDIUM, {}, memory};
            for (const vec3f top : tops) {
                const f32 right = exact(scene, {.pos = top}).r;
                ret += step > 11 ? std::abs(lit.on(top) - right) / right : 0.0F;
            }
        }
        return ret;
    };
    Memory memory;
    const f64 with = wrong(&memory);
    const f64 without = wrong(nullptr);
    EXPECT_LT(with, 1.02 * without);
}

TEST(RadianceCascades, NewLightIsThereAtOnceWithAMemory) {
    light::Scene scene;
    scene.sky = vec3f{0.1F};
    scene.glows.push_back(lampAt({-0.9F, 0.3F, 0.6F}));
    scene.add(wall(0.9F, 0.8F, 0.8F));
    constexpr std::array PLACES{vec2f{0.0F, 0.0F}, vec2f{0.6F, 0.4F}, vec2f{-0.4F, -0.8F}, vec2f{1.6F, 0.8F}};
    // The lamp gets brighter and darker, then another one is there, and then the camera jumps.
    const auto draw = [&](Memory* memory) {
        std::vector<f32> ret;
        for (const u32 step : {0, 1, 2, 3, 4}) {
            scene.glows[0] = lampAt(step < 3 ? vec3f{-0.9F, 0.3F, 0.6F} : vec3f{0.9F, -0.4F, 0.6F});
            scene.glows[0].intensity *= step == 1 ? 4.0F : 1.0F;
            const Indirect lit{light::renderInputs(scene, moved(step < 4 ? 0 : 30)), scene, GiQuality::MEDIUM, {}, memory};
            std::ranges::transform(PLACES, std::back_inserter(ret), [&](vec2f place) { return lit.ground(place); });
        }
        return ret;
    };
    Memory memory;
    const auto is_now = draw(&memory);
    const auto should_be = draw(nullptr);
    for (usize i = 0; i < is_now.size(); ++i) {
        // The rest comes in the next pictures. Without a limit it would still be the old light, 4 times as much or a quarter.
        EXPECT_NEAR(is_now[i] / should_be[i], 1.0F, 0.6F) << "step " << i / PLACES.size() << ", place " << i % PLACES.size();
    }
    // Soon it is exact.
    const auto in = light::renderInputs(scene, moved(30));
    for (u32 i = 0; i < 40; ++i) {
        const Indirect more{in, scene, GiQuality::MEDIUM, {}, &memory};
    }
    const Indirect is{in, scene, GiQuality::MEDIUM, {}, &memory};
    const Indirect should{in, scene};
    for (const vec2f place : PLACES) {
        EXPECT_NEAR(is.ground(place) / should.ground(place), 1.0F, 0.02F) << place.x << ", " << place.y;
    }
}

// Pixels between the same four probes must not have a limit together for what they remember: then a shadow that moves would be made of squares.
TEST(RadianceCascades, ShadowsThatMoveAreSmoothWithAMemory) {
    const light::View view{{}, {320, 1080}};  // Twelve pixels from one probe to the next
    // How much the light bends from pixel to pixel
    const auto steps = [](const Indirect& lit) {
        f64 ret = 0.0;
        for (i32 y = 0; y < 60; ++y) {
            for (i32 x = 0; x < 160; ++x) {
                const vec2u pixel = lit.in().view.guard() + vec2u{as<u32>(80 + x), as<u32>(420 + (4 * y))};
                const f32 here = lit.at(pixel).r;
                ret += std::abs(lit.at(pixel - vec2u{1, 0}).r + lit.at(pixel + vec2u{1, 0}).r - (2.0F * here)) / (here + 0.05F);
            }
        }
        return ret;
    };
    const auto walk = [&](Memory* memory) {
        f64 ret = 0.0;
        for (u32 step = 0; step < 12; ++step) {
            light::Scene scene;
            scene.sky = vec3f{0.02F};
            scene.glows.push_back(lampAt({0.0F, 4.5F, 1.2F}));
            // Outside of what is measured, so only its shadow is there.
            scene.add({.center = {-1.0F + (0.12F * as<f32>(step)), 3.4F, 0.75F}, .half = {0.4F, 0.3F, 0.75F}, .material = {.albedo = vec3f{0.0F}}});
            const Indirect lit{light::renderInputs(scene, view), scene, GiQuality::MEDIUM, {}, memory};
            ret += step > 7 ? steps(lit) : 0.0;
        }
        return ret;
    };
    Memory memory;
    const f64 with = walk(&memory);
    const f64 without = walk(nullptr);
    EXPECT_LT(with, 1.7 * without) << with << " and " << without;  // With squares it is nearly 5 times as much.
}

// From this far, a boot is about as far away as the ground below it. When it goes, that ground must not remember the light on top of it.
TEST(RadianceCascades, GroundDoesNotRememberWhatHasStoodOnIt) {
    const light::View view{{.pitch = 0.9F, .distance = 16.0F}, {480, 270}, 16};
    const auto walk = [&](Memory* memory) {
        std::vector<f32> ret;
        for (u32 step = 0; step < 6; ++step) {
            const f32 end = 0.16F * as<f32>(step);
            light::Scene scene;
            scene.sky = vec3f{0.02F};
            scene.glows.push_back(lampAt({0.0F, 3.2F, 0.35F}));  // It is low, so its light gets on top, and the ground behind is in the shadow.
            scene.add({.center = {0.0F, end + 0.4F, 0.05F}, .half = {1.2F, 0.4F, 0.05F}, .material = {.albedo = vec3f{0.0F}, .moves = true}});
            const Indirect lit{light::renderInputs(scene, view), scene, GiQuality::MEDIUM, {}, memory};
            for (i32 i = 0; step > 0 && i < 12; ++i) {
                ret.push_back(lit.ground({-0.6F + (0.1F * as<f32>(i)), end - 0.04F}));
            }
        }
        return ret;
    };
    Memory memory;
    const auto with = walk(&memory);
    const auto without = walk(nullptr);
    for (usize i = 0; i < with.size(); ++i) {
        EXPECT_NEAR(with[i] / without[i], 1.0F, 0.02F) << "step " << 1 + (i / 12) << ", place " << i % 12;
    }
}

// As large as in the game: texels of four pixels, and things that are smaller than one or larger.
TEST(RadianceCascades, SmallThingsThatGlowKeepTheirLightOnTheirWay) {
    const light::View view{{}, {320, 1080}};
    const f32 pixel = 1.0F / view.pixelsPerUnit();
    constexpr std::array PLACES{vec2f{-0.5F, 0.1F}, vec2f{0.6F, -0.3F}, vec2f{0.1F, -0.8F}, vec2f{1.7F, 0.9F}};
    struct Size {
        f32 half;  ///< In pixels
        f32 change;
    };
    for (const auto& [half, change] : {Size{1.5F, 1.6F}, Size{4.0F, 1.09F}, Size{14.0F, 1.11F}}) {
        std::array<f32, PLACES.size()> low{};
        std::array<f32, PLACES.size()> high{};
        low.fill(inf<f32>());
        for (u32 step = 0; step < 6; ++step) {
            light::Scene scene;
            scene.soil.albedo = vec3f{0.0F};
            scene.add({.center = {pixel * as<f32>(step), 0.0F, 0.3F},
                       .half = {half * pixel, half * pixel, 0.1F},
                       .material = {.albedo = vec3f{0.0F}, .emission = vec3f{40.0F}}});
            const Indirect lit{scene, view};
            for (usize i = 0; i < PLACES.size(); ++i) {
                const f32 light = lit.ground(PLACES[i]) / exact(scene, {.pos = {PLACES[i], 0.0F}}).r;
                low[i] = std::min(low[i], light);
                high[i] = std::max(high[i], light);
            }
        }
        for (usize i = 0; i < PLACES.size(); ++i) {
            EXPECT_LT(high[i], change * low[i]) << half << " pixels: from " << low[i] << " to " << high[i] << " at " << PLACES[i].x << ", " << PLACES[i].y;
            EXPECT_TRUE(low[i] > 0.3F && high[i] < 1.0F) << half << " pixels: from " << low[i] << " to " << high[i];
        }
    }
}

struct WholeScene {
    std::string_view name;
    f32 mean, p99;  ///< What they are now
    GiQuality quality = GiQuality::MEDIUM;
    light::View view{{}, {480, 270}, 16};
};
class WholeScenes : public testing::TestWithParam<WholeScene> {};
INSTANTIATE_TEST_SUITE_P(RadianceCascades, WholeScenes,
                         testing::Values(WholeScene{"yard", 0.0061F, 0.0573F}, WholeScene{"yard", 0.0174F, 0.0796F, GiQuality::LOW, MOVED},
                                         WholeScene{"yard", 0.0050F, 0.0402F, GiQuality::HIGH}, WholeScene{"yard", 0.0050F, 0.0358F, GiQuality::ULTRA},
                                         WholeScene{"room", 0.0130F, 0.1196F}, WholeScene{"lava_river", 0.0187F, 0.1930F},
                                         WholeScene{"steep_slope", 0.0148F, 0.0348F}, WholeScene{"sunlit_wall", 0.0073F, 0.0848F},
                                         WholeScene{"projectiles", 0.0091F, 0.0338F}, WholeScene{"glow_sphere", 0.0064F, 0.0448F},
                                         WholeScene{"enemies", 0.0423F, 0.1920F, GiQuality::MEDIUM, {{}, {480, 1080}, 64}},
                                         WholeScene{"seed1006", 0.0446F, 0.2719F, GiQuality::MEDIUM, FLAT},
                                         // They notice most when neighbours that touch leave a gap, light gets out of things, small tops find no probe, and
                                         // a ray mixes up its lights
                                         WholeScene{"seed1040", 0.0175F, 0.1038F}, WholeScene{"seed1019", 0.0171F, 0.0807F},
                                         WholeScene{"seed1045", 0.0242F, 0.0921F, GiQuality::MEDIUM, FLAT}, WholeScene{"seed1042", 0.0046F, 0.0219F}),
                         [](const auto& info) { return fmt::format("{}{}", info.param.name, info.index); });

TEST_P(WholeScenes, HaveTheRightLight) {
    const auto& [name, mean, p99, quality, view] = GetParam();
    const auto scene = unwrap(light::makeScene(name));
    const Indirect lit{scene, view, quality};
    RNG rng{7};
    std::vector<vec3f> results;
    std::vector<vec3f> truth;
    while (results.size() < 120) {
        const vec2u pixel = vec2u{rng.rngu(0, view.visible().x - 1), rng.rngu(0, view.visible().y - 1)} + view.guard();
        if (lit.in().occluder[pixel] != light::Occluder::NONE) {
            results.push_back(lit.at(pixel));
            truth.push_back(exact(scene, {.pos = lit.in().position(pixel), .normal = lit.in().normal[pixel]}));
        }
    }
    const auto errors = light::compare(results, truth);
    EXPECT_LT(errors.mean, 1.2F * mean);
    EXPECT_LT(errors.p99, 1.2F * p99);
    EXPECT_LT(std::abs(errors.bias), 0.02F);
}

// Weak cards and previews
TEST(RadianceCascades, NothingWithoutQualityOrInASmallPicture) {
    const auto scene = unwrap(light::makeScene("furnace"));
    const auto in = light::renderInputs(scene, SMALL);
    const light::CardInputs inputs{in, scene};
    const RadianceCascades off{GiQuality::OFF};
    const RadianceCascades medium{};
    GraphCache cache;
    runGraph(cache, [&](Graph& g) {
        EXPECT_FALSE(off.draw(g, inputs.import(g)).has_value());
        auto small = inputs.import(g);
        ViewData view = small.view;
        view.visible = {63.0F, 200.0F};
        EXPECT_FALSE(medium.draw(g, {.view = view}).has_value());
        EXPECT_TRUE(medium.draw(g, small).has_value());
    });
}

// Half floats end at 65504, and what is endless would spread to all places around it.
TEST(RadianceCascades, VeryBrightLightIsNotEndless) {
    auto scene = unwrap(light::makeScene("yard"));
    scene.sky = vec3f{60000.0F, 100.0F, 0.0F};
    const Indirect sky{scene};
    sky.each([&](vec2u pixel) {
        const vec3f one = sky.at(pixel) / PI;
        ASSERT_TRUE(one.r > 0.0F && one.r < 65504.0F && one.g > 0.0F && one.g < 1000.0F) << one.r << " and " << one.g << " at " << pixel.x << ", " << pixel.y;
    });

    // In the corner of a wide picture, where places are large numbers too. What the second one is times its place is more than a half float can be.
    const light::View wide{{}, {640, 270}, 16};
    const vec3f through = wide.ray({40.0F, 24.0F});
    const vec3f lamp = wide.eye() + (through * ((0.5F - wide.eye().z) / through.z));
    for (const f32 power : {100.0F, 1000.0F}) {
        light::Scene dark;
        dark.glows.push_back({.center = lamp, .half = vec3f{0.12F}, .intensity = vec3f{power}});
        const Indirect lit{dark, wide};
        lit.each([&](vec2u pixel) { ASSERT_TRUE(std::isfinite(lit.at(pixel).r)) << power << " at " << pixel.x << ", " << pixel.y; });
        EXPECT_GT(lit.ground({lamp.x + 0.5F, lamp.y - 0.5F}), power < 1000.0F ? 20.0F : 0.0F);
    }
}

// Whoever turns the camera up sees places where nobody has drawn anything. They are black, and spoil no light of others.
TEST(RadianceCascades, PlacesWithNothingDoNoHarm) {
    const auto scene = unwrap(light::makeScene("yard"));
    const light::View view{{}, {160, 128}, 16};
    const vec2u size = view.extent();
    const u32 edge = size.y / 2;
    auto in = light::renderInputs(scene, view);
    const Indirect whole{in, scene};
    for (u32 i = 0; i < size.x * edge; ++i) {
        const vec2u pixel{i % size.x, i / size.x};
        in.depth[pixel] = inf<f32>();
        in.ground[pixel] = inf<f32>();
        in.source[pixel] = vec3f{0.0F};
        in.emission[pixel] = vec3f{0.0F};
        in.media[pixel] = {};
    }
    const Indirect half{std::move(in), scene};
    u32 far_away = 0;
    u32 changed = 0;
    half.each([&](vec2u pixel) {
        const f32 light = glm::compAdd(half.at(pixel));
        ASSERT_TRUE(light >= 0.0F && light < 300.0F) << light << " at " << pixel.x << ", " << pixel.y;
        ASSERT_EQ(light > 0.0F, pixel.y >= edge) << pixel.x << ", " << pixel.y;
        if (pixel.y > size.y - view.guard() - 12) {
            const f32 before = glm::compAdd(whole.at(pixel));
            ++far_away;
            changed += std::abs(light - before) > 0.25F * before ? 1 : 0;
        }
    });
    EXPECT_LT(changed, far_away / 10);
}

// Fog and smoke in front of an open window
TEST(RadianceCascades, WhereNothingIsThereIsTheSky) {
    auto scene = unwrap(light::makeScene("yard"));
    scene.sky = {0.3F, 0.5F, 0.9F};
    auto in = light::renderInputs(scene, SMALL);
    const vec2u size = in.view.extent();
    for (u32 i = 0; i < size.x * size.y / 2; ++i) {
        const vec2u pixel{i % size.x, i / size.x};
        in.depth[pixel] = inf<f32>();
        in.ground[pixel] = inf<f32>();
        in.source[pixel] = vec3f{0.0F};
        in.emission[pixel] = vec3f{0.0F};
        in.media[pixel] = {};
    }
    const light::CardInputs inputs{in, scene};
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    const RadianceCascades cascades;
    GraphCache cache;
    std::array<Pixels, 3> colors;
    cascades::Layout layout;
    vec3f far_ground{0.0F};
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto all = inputs.import(g);
        far_ground = all.far_ground;
        const auto out = cascades.draw(g, all).value();
        layout = out.layout;
        for (usize i = 0; i < 3; ++i) {
            colors.at(i) = {g, out.colors.at(i)};
        }
    });
    const auto& level = layout.level[0];
    for (glm::length_t i = 0; i < 3; ++i) {
        const auto light = colors.at(as<usize>(i)).read(point);
        const vec4f open = 0.5F * PI * vec4f{0, 0, scene.sky[i] - far_ground[i], scene.sky[i] + far_ground[i]};
        for (u32 x = 0; x < level.size.x; ++x) {  // The first row
            EXPECT_LT(glm::distance(light[x], open), 0.01F) << x << " " << i;
        }
        EXPECT_GT(glm::distance(light[(level.size.x * (level.size.y - 1)) + (level.size.x / 2)], open), 0.01F);
    }
}
