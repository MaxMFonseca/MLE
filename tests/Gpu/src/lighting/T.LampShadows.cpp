#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "Stage.h"
#include "mle/utils/RNG.h"

namespace {
constexpr vec3f UP{0.0F, 0.0F, 1.0F};

Shot night(std::vector<Lamp> lamps) {
    return {.day = {.sun_power = 0.0F, .sky_power = 0.0F}, .lamps = std::move(lamps), .ambient = false};
}
/// How much of the light of a shot is left at some places when its lamps have shadows: from 0 to 1, or -1 where there is no light anyway
std::vector<f32> leftAt(const Stage& stage, const Shot& shot, const std::vector<Stage::Hit>& places) {
    std::vector<LightProbe> probes;
    probes.reserve(places.size());
    for (const auto& place : places) {
        const vec3f to_eye = glm::normalize(shot.camera.pos - place.pos);
        probes.push_back({.pos = place.pos,
                          .normal = place.normal,
                          .to_eye = to_eye,
                          .to_light = UP,
                          .albedo = vec3f{1.0F},
                          .roughness = 1.0F,
                          .metal = 0.0F,
                          .occlusion = 1.0F});
    }
    Shot simple = shot;
    simple.lamp_shadows = nullptr;
    const auto with = probeLight(stage, shot, probes);
    const auto without = probeLight(stage, simple, probes);
    std::vector<f32> ret;
    ret.reserve(places.size());
    for (usize i = 0; i < places.size(); ++i) {
        ret.push_back(without[i].direct.g > 1e-4F ? with[i].direct.g / without[i].direct.g : -1.0F);
    }
    return ret;
}
/// The largest difference between two pictures, as part of the brighter one
f32 worst(const Photo& a, const Photo& b) {
    f32 ret = 0.0F;
    for (usize i = 0; i < a.lit.size(); ++i) {
        const f32 most = std::max({a.lit[i].g, b.lit[i].g, 1e-3F});
        ret = std::max(ret, std::abs(a.lit[i].g - b.lit[i].g) / most);
    }
    return ret;
}
/// Of 1000 pixels, how many are different
f32 different(const Photo& a, const Photo& b) {
    f32 ret = 0.0F;
    for (usize i = 0; i < a.lit.size(); ++i) {
        ret += std::abs(a.lit[i].g - b.lit[i].g) > 0.01F * std::max(b.lit[i].g, 1e-3F) ? 1.0F : 0.0F;
    }
    return 1000.0F * ret / as<f32>(a.lit.size());
}
/// Not in one of the shapes, or right at it
bool isFree(const Stage& stage, vec3f pos) {
    return std::ranges::none_of(stage.shapes_, [&](const Shape& shape) {
        const vec3f p = glm::abs(glm::transpose(mat3f{shape.axes}) * (pos - shape.center)) / shape.size;
        return shape.ball != 0 ? glm::length(p) < 1.05F : std::max({p.x, p.y, p.z}) < 1.05F;
    });
}
/// Whether the light of the lamp gets there, as rays say it. Nothing where that is not clear: at the edge of a shadow, and in a corner between two things.
std::optional<bool> isDark(const Stage& stage, const Stage::Hit& hit, vec3f lamp) {
    // Nothing here has a hollow, so only the others can be in its way.
    Stage others = stage;
    others.shapes_.erase(others.shapes_.begin() + (hit.shape - stage.shapes_.data()));
    const auto is_behind = [&](vec3f pos) { return others.trace(Ray3f::fromTo(lamp, pos)).distance < glm::distance(pos, lamp); };
    // As wide as the filter, across the ray
    const f32 around = 0.02F + (0.03F * glm::distance(hit.pos, lamp));
    const vec3f ray = glm::normalize(lamp - hit.pos);
    const vec3f side = glm::normalize(glm::cross(ray, std::abs(ray.z) < 0.9F ? UP : vec3f{1.0F, 0.0F, 0.0F}));
    const vec3f other = glm::cross(ray, side);
    const bool ret = is_behind(hit.pos);
    for (u32 i = 0; i < 75; ++i) {
        const vec3f across = (side * (0.5F * (as<f32>(i % 5) - 2.0F))) + (other * (0.5F * (as<f32>(i / 5 % 5) - 2.0F)));
        if (is_behind(hit.pos + (((hit.normal * (0.5F * as<f32>(i / 25))) + across) * around)) != ret) {
            return std::nullopt;
        }
    }
    return ret;
}
struct Places {
    std::vector<Stage::Hit> hits;
    std::vector<bool> dark;
};
/// So many places in the picture where it is clear
Places clearPlaces(const Stage& stage, const Shot& shot, RNG& rng, usize count) {
    Places ret;
    while (ret.hits.size() < count) {
        const vec3f from{rng.rngf(-12.0F, 12.0F), rng.rngf(-6.0F, 6.0F), rng.rngf(0.5F, 8.0F)};
        const auto hit = stage.trace({from, {rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 0.2F)}});
        const auto pixel = hit.shape != nullptr ? shot.camera.project(hit.pos, vec2f{shot.view.visible}) : std::nullopt;
        if (!pixel || glm::any(glm::lessThan(*pixel, vec2f{0.0F})) || glm::any(glm::greaterThan(*pixel, vec2f{shot.view.visible}))) {
            continue;
        }
        if (const auto is_dark = isDark(stage, hit, shot.lamps.front().pos)) {
            ret.hits.push_back(hit);
            ret.dark.push_back(*is_dark);
        }
    }
    return ret;
}
}  // namespace

// Rays from the lamp to many places, once with a processor and once with the map
TEST(LampShadows, WhatIsInTheWayMakesItDark) {
    RNG rng{21};
    u32 dark = 0;
    u32 bright = 0;
    u32 almost = 0;
    for (u64 scene = 0; scene < 4; ++scene) {
        const Stage stage = Stage::random(40 + scene);
        for (const f32 height : {0.7F, 2.5F, 7.0F}) {
            vec3f lamp{0.0F};
            do {
                lamp = {rng.rngf(-6.0F, 6.0F), rng.rngf(-4.0F, 4.0F), height};
            } while (!isFree(stage, lamp));
            LampShadows shadows;
            Shot shot = night({{.pos = lamp, .power = 5.0F, .reach = 30.0F, .shadow = true}});
            shot.lamp_shadows = &shadows;
            const auto places = clearPlaces(stage, shot, rng, 500);
            const auto left = leftAt(stage, shot, places.hits);
            for (usize i = 0; i < left.size(); ++i) {
                if (left[i] >= 0.0F) {
                    const f32 off = std::abs(left[i] - (places.dark[i] ? 0.0F : 1.0F));
                    almost += off > 0.02F ? 1 : 0;  // Between two of the rays above there can be a corner of something.
                    EXPECT_LT(off, 0.2F) << fmt::format("scene {}, lamp {}, at {}", scene, lamp, places.hits[i].pos);
                    ++(places.dark[i] ? dark : bright);
                }
            }
        }
    }
    EXPECT_GT(dark, 500U);
    EXPECT_GT(bright, 1'500U);
    EXPECT_LT(almost, 5U);
}

// In a room without anything in it a lamp shines everywhere: no patterns on surfaces, and no lines where two sides of the map meet.
TEST(LampShadows, NoSurfaceShadesItself) {
    for (const f32 slope : {0.0F, 30.0F, 70.0F}) {
        for (const vec3f pos : {vec3f{0.0F, 0.0F, 0.3F}, vec3f{2.0F, 1.0F, 2.0F}, vec3f{-3.0F, 0.5F, 9.0F}}) {
            Stage stage;
            const quat turn = glm::angleAxis(glm::radians(slope), vec3f{1.0F, 0.0F, 0.0F});
            stage.ground({}, glm::radians(slope));
            stage.box(turn * vec3f{-8.0F, 0.0F, 0.0F}, {1.0F, 50.0F, 50.0F}, {}, turn);
            stage.box(turn * vec3f{8.0F, 0.0F, 0.0F}, {1.0F, 50.0F, 50.0F}, {}, turn * glm::angleAxis(0.3F, UP));
            LampShadows shadows;
            Shot shot = night({{.pos = turn * pos, .power = 10.0F, .reach = 100.0F, .shadow = true}});
            const auto without = photograph(stage, shot);
            shot.lamp_shadows = &shadows;
            // Where a wall meets the ground, the filter sees a little of both.
            EXPECT_LT(different(photograph(stage, shot), without), 10.0F) << "slope " << slope << fmt::format(", lamp {}", pos);
            EXPECT_GT(shadows.drawn_, 0U);

            Stage ground;
            ground.ground({}, glm::radians(slope));
            LampShadows others;
            shot.lamp_shadows = &others;
            const auto with = photograph(ground, shot);
            shot.lamp_shadows = nullptr;
            EXPECT_LT(worst(with, photograph(ground, shot)), 0.02F) << "slope " << slope << fmt::format(", lamp {}, without walls", pos);
        }
    }
    Stage ball;
    ball.ball({}, vec3f{4.0F});
    LampShadows shadows;
    Shot shot = night({{.pos = {5.0F, -2.0F, 6.0F}, .power = 10.0F, .reach = 100.0F, .shadow = true}});
    const auto without = photograph(ball, shot);
    shot.lamp_shadows = &shadows;
    EXPECT_LT(worst(photograph(ball, shot), without), 0.03F);
}

TEST(LampShadows, ThereIsNoGapUnderAFoot) {
    Stage stage;
    stage.ground();
    stage.box({0.0F, 0.0F, 0.1F}, {0.15F, 0.3F, 0.1F});
    for (const f32 distance : {1.0F, 3.0F, 8.0F}) {  // The lamp is on the left.
        LampShadows shadows;
        Shot shot = night({{.pos = {-distance, 0.0F, 0.5F * distance}, .power = 10.0F, .reach = 30.0F, .shadow = true}});
        shot.lamp_shadows = &shadows;
        for (const f32 behind : {0.001F, 0.01F, 0.03F}) {
            EXPECT_LT(leftAt(stage, shot, {{.pos = {0.15F + behind, 0.0F, 0.0F}, .normal = UP}}).front(), 0.1F) << behind << " behind it, lamp " << distance;
        }
    }
}

// Where nothing moves, nothing has to be drawn, wherever the camera goes.
TEST(LampShadows, WhatIsTheSameIsNotDrawnAgain) {
    const Stage stage = Stage::random(50);
    LampShadows shadows;
    Shot shot = night({{.pos = {-4.0F, 1.0F, 2.5F}, .power = 5.0F, .shadow = true}, {.pos = {5.0F, -1.0F, 3.0F}, .power = 5.0F, .shadow = true}});
    shot.lamp_shadows = &shadows;
    const auto first = photograph(stage, shot);
    EXPECT_EQ(shadows.drawn_, 12U);
    const auto second = photograph(stage, shot);
    EXPECT_EQ(shadows.drawn_, 0U);
    EXPECT_EQ(first.lit, second.lit);

    shot.camera = gameCamera({1.0F, 0.5F, 0.0F}, 1.1F);
    shot.lamps[0].power = 6.0F;  // Its fire flickers.
    const auto moved = photograph(stage, shot);
    EXPECT_EQ(shadows.drawn_, 0U);
    LampShadows others;
    shot.lamp_shadows = &others;
    EXPECT_EQ(moved.lit, photograph(stage, shot).lit);

    shot.lamp_shadows = &shadows;
    shot.lamp_things = 2;
    std::ignore = photograph(stage, shot);
    EXPECT_EQ(shadows.drawn_, 12U);
    shot.lamps[1].pos.x += 0.1F;
    const auto carried = photograph(stage, shot);
    EXPECT_EQ(shadows.drawn_, 6U);
    LampShadows fresh;
    shot.lamp_shadows = &fresh;
    EXPECT_EQ(carried.lit, photograph(stage, shot).lit);
    shot.lamp_shadows = &shadows;
    shot.lamp_things = LampShadows::ALWAYS;
    std::ignore = photograph(stage, shot);
    std::ignore = photograph(stage, shot);
    EXPECT_EQ(shadows.drawn_, 12U);
}

// The camera looks at the light of a lamp that is far to the right: nobody needs what this lamp sees on its other side.
TEST(LampShadows, SidesThatNobodySeesAreNotDrawn) {
    const Stage stage = Stage::random(51);
    LampShadows shadows;
    Shot shot = night({{.pos = {26.0F, 0.0F, 2.0F}, .power = 50.0F, .reach = 12.0F, .shadow = true}});
    shot.lamp_shadows = &shadows;
    const auto right = photograph(stage, shot);
    EXPECT_GT(shadows.drawn_, 0U);
    EXPECT_LT(shadows.drawn_, 6U);
    shot.camera = gameCamera({26.0F, 0.0F, 0.0F});
    const auto all = photograph(stage, shot);  // Those that were left out come now.
    LampShadows others;
    shot.lamp_shadows = &others;
    EXPECT_EQ(all.lit, photograph(stage, shot).lit);
    EXPECT_EQ(others.drawn_, 6U);
}

TEST(LampShadows, MoreLampsAndOtherSizes) {
    const Stage stage = Stage::random(52);
    LampShadows shadows;
    Shot shot = night({});
    shot.lamp_shadows = &shadows;
    EXPECT_EQ(worst(photograph(stage, shot), photograph(stage, shot)), 0.0F);
    EXPECT_FALSE(shadows.map().has_value()) << "Nobody needs one.";
    const auto compare = [&](const std::string& what) {
        const auto is = photograph(stage, shot);
        LampShadows others;
        shot.lamp_shadows = &others;
        EXPECT_LT(worst(is, photograph(stage, shot)), 1e-3F) << what;
        shot.lamp_shadows = &shadows;
    };
    for (const f32 x : {-8.0F, -5.0F, -2.0F, 1.0F, 4.0F, 7.0F}) {
        shot.lamps.push_back({.pos = {x, 0.5F * x, 3.0F}, .power = 3.0F, .shadow = true});
        compare(fmt::format("{} lamps", shot.lamps.size()));
    }
    {
        const Setting size{"gfx.lamp_shadow_size", "256"};
        compare("a smaller map");
        EXPECT_EQ(shadows.image_->extent(), vec2u{256});
    }
    compare("and a large one again");
    Shot simple = shot;
    simple.lamp_shadows = nullptr;
    const auto without = photograph(stage, simple);
    shot.lamp_shadows = &shadows;
    EXPECT_GT(worst(photograph(stage, shot), without), 0.5F);
    const Setting off{"gfx.lamp_shadows", "0"};
    EXPECT_EQ(photograph(stage, shot).lit, without.lit);
    EXPECT_EQ(shadows.image_, nullptr) << "Its memory is free again.";
}
