#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

#include "TestUtils.h"
#include "mle/lighting/GBuffer.h"
#include "mle/lighting/LampShadows.h"
#include "mle/utils/RNG.h"

namespace {
constexpr f32 DT = 1.0F / 60.0F;

ViewData gameView() {
    return viewData(Camera::lookAt({0.0F, -8.0F, 23.0F}, {}), {.visible = {320, 180}});
}
std::vector<Lamp> row(u32 count) {
    std::vector<Lamp> ret(count);
    for (u32 i = 0; i < count; ++i) {
        ret[i] = {.pos = {as<f32>(i) - (0.5F * as<f32>(count)), 0.0F, 2.0F}, .power = 1.0F + (0.1F * as<f32>(i)), .reach = 6.0F, .shadow = true};
    }
    return ret;
}
}  // namespace

// Around the lamp nothing is missing, and at the edges of a side there is still a little more for the filter.
TEST(LampShadows, SixSidesSeeEverything) {
    RNG rng{3};
    const vec3f lamp{2.0F, -3.0F, 1.0F};
    for (const u32 size : {256U, 512U}) {
        const f32 border = 2.0F * SHADOW_RADIUS / as<f32>(size);  // From -1 to 1
        for (u32 i = 0; i < 5'000; ++i) {
            const vec3f way = glm::normalize(vec3f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F)}) * rng.rngf(0.1F, 20.0F);
            const f32 longest = std::max({std::abs(way.x), std::abs(way.y), std::abs(way.z)});
            u32 seen = 0;
            for (u32 side = 0; side < LampShadows::SIDES; ++side) {
                const vec4f p = LampShadows::sideOf(lamp, side, size) * vec4f{lamp + way, 1.0F};
                const vec2f at = glm::abs(vec2f{p} / p.w);
                if (p.w > 0.0F && std::max(at.x, at.y) <= 1.0F) {
                    ++seen;
                }
                if (way[as<glm::length_t>(side / 2)] == (side % 2 == 0 ? longest : -longest)) {
                    ASSERT_NEAR(p.w, longest, 1e-4F);
                    ASSERT_NEAR(p.z / p.w, LAMP_NEAR / longest, 1e-5F);
                    ASSERT_LE(std::max(at.x, at.y), 1.0F - border + 1e-5F);
                }
            }
            ASSERT_GE(seen, 1U);
        }
    }
}

// More lamps than maps, and one of them gets brighter and brighter. Whoever has to go for it does so little by little.
TEST(LampShadows, WithTooManyLampsNoShadowPops) {
    const auto view = gameView();
    auto lamps = row(12);
    LampShadows shadows;
    std::vector<f32> before;
    u32 changes = 0;
    for (u32 step = 0; step < 2000; ++step) {
        const f32 power = 0.002F * as<f32>(step);
        lamps[0].power = power;
        shadows.choose(lamps, view, 6, DT);
        ASSERT_EQ(shadows.lamps().size(), lamps.size());
        ASSERT_LE(shadows.wishes_.size(), 6U);
        ASSERT_GE(std::ranges::count(shadows.lamps(), 1.0F, &LampShadow::strength), 3) << "Most of them have all of it.";
        for (usize i = 0; i < before.size(); ++i) {
            ASSERT_NEAR(shadows.lamps()[i].strength, before[i], 0.1F) << "lamp " << i << " when the first has " << power;
            changes += shadows.lamps()[i].strength != before[i] ? 1 : 0;
        }
        before.clear();
        std::ranges::transform(shadows.lamps(), std::back_inserter(before), &LampShadow::strength);
    }
    EXPECT_GT(changes, 20U);
    EXPECT_EQ(shadows.lamps()[0].strength, 1.0F);
    for (u32 i = 0; i < 60; ++i) {
        shadows.choose(lamps, view, 12, DT);
    }
    EXPECT_EQ(std::ranges::count(shadows.lamps(), 1.0F, &LampShadow::strength), 12) << "There is place for all.";
    shadows.choose(lamps, view, 0, DT);
    EXPECT_EQ(std::ranges::count(shadows.lamps(), 0.0F, &LampShadow::strength), 12);
}

// Many fires that are about as bright: which of them is the brightest changes with each picture.
TEST(LampShadows, FiresThatFlickerDoNotTakeTheShadowsOfEachOther) {
    RNG rng{7};
    const auto view = gameView();
    auto lamps = row(38);
    for (auto& lamp : lamps) {
        lamp.pos.x *= 0.5F;
        lamp.reach = 30.0F;
    }
    LampShadows shadows;
    std::vector<f32> first;
    for (u32 picture = 0; picture < 300; ++picture) {
        for (auto& lamp : lamps) {
            lamp.power = rng.rngf(0.88F, 1.12F);
        }
        shadows.choose(lamps, view, 16, DT);
        std::vector<f32> now;
        std::ranges::transform(shadows.lamps(), std::back_inserter(now), &LampShadow::strength);
        if (first.empty()) {
            first = now;
            EXPECT_EQ(std::ranges::count(now, 1.0F), 16);
        }
        ASSERT_EQ(now, first) << "picture " << picture;
    }
}

// Light from outside gets into the picture too, but the farther away it is the less there is of it.
TEST(LampShadows, LampsInThePictureComeFirst) {
    std::vector<Lamp> lamps;
    lamps.reserve(24);
    for (u32 i = 0; i < 8; ++i) {
        lamps.push_back({.pos = {as<f32>(i) - 3.5F, 0.0F, 2.0F}, .reach = 30.0F, .shadow = true});
    }
    for (u32 i = 0; i < 16; ++i) {
        lamps.push_back({.pos = {as<f32>(i) - 7.5F, -28.0F, 2.0F}, .power = 5.0F, .reach = 30.0F, .shadow = true});
    }
    LampShadows shadows;
    shadows.choose(lamps, gameView(), 8, DT);
    for (usize i = 0; i < lamps.size(); ++i) {
        EXPECT_EQ(shadows.lamps()[i].strength, i < 8 ? 1.0F : 0.0F) << i;
    }
}

// Somebody walks past more lamps than there are maps.
TEST(LampShadows, AShadowComesAndGoesInHalfASecond) {
    auto lamps = row(60);
    LampShadows shadows;
    std::vector<f32> before;
    const auto next = [&](f32 x) {
        shadows.choose(lamps, viewData(Camera::lookAt({x, -8.0F, 23.0F}, {x, 0.0F, 0.0F}), {.visible = {320, 180}}), 8, DT);
        u32 changes = 0;
        for (usize i = 0; i < before.size(); ++i) {
            EXPECT_NEAR(shadows.lamps()[i].strength, before[i], (DT / 0.5F) + 1e-4F) << "lamp " << i << " at " << x;
            changes += shadows.lamps()[i].strength != before[i] ? 1 : 0;
        }
        before.clear();
        std::ranges::transform(shadows.lamps(), std::back_inserter(before), &LampShadow::strength);
        return changes;
    };
    u32 changes = 0;
    for (u32 i = 0; i < 300; ++i) {
        changes += next(-20.0F + (0.1F * as<f32>(i)));
    }
    EXPECT_GT(changes, 100U);
    for (u32 i = 0; i < 90; ++i) {
        next(9.9F);
    }
    EXPECT_EQ(next(9.9F), 0U) << "Whoever stands still sees nothing change.";
    EXPECT_EQ(std::ranges::count(before, 1.0F), 8);
    EXPECT_EQ(std::ranges::count(before, 0.0F), 52);
}

TEST(LampShadows, OnlyLampsThatWantOneAndAreSeenHaveOne) {
    const f32 nan = std::nanf("");
    const std::vector<Lamp> lamps{{.pos = {0, 0, 2}},
                                  {.pos = {1, 0, 2}, .shadow = true},
                                  {.pos = {500, 0, 2}, .shadow = true},
                                  {.pos = {nan, 0, 2}, .shadow = true},
                                  {.pos = {0, 1, 2}, .reach = nan, .shadow = true},
                                  {.pos = {0, 2, 2}, .power = 0.0F, .shadow = true}};
    LampShadows shadows;
    shadows.choose(lamps, gameView(), 16, DT);
    ASSERT_EQ(shadows.lamps().size(), lamps.size());
    for (usize i = 0; i < lamps.size(); ++i) {
        EXPECT_EQ(shadows.lamps()[i].strength, i == 1 ? 1.0F : 0.0F) << i;
    }
}

// Or everything would have to be drawn again.
TEST(LampShadows, ALampKeepsItsPlace) {
    const auto view = gameView();
    auto lamps = row(4);
    LampShadows shadows;
    const auto next = [&] {
        ++shadows.picture_;
        shadows.choose(lamps, view, 8, DT);
        shadows.settle(lamps);
        std::vector<u32> ret;
        std::ranges::transform(shadows.lamps(), std::back_inserter(ret), &LampShadow::layer);
        EXPECT_EQ(std::set<u32>(ret.begin(), ret.end()).size(), ret.size()) << "Each has its own.";
        return ret;
    };
    const auto first = next();
    for (const u32 layer : first) {
        EXPECT_EQ(layer % LampShadows::SIDES, 0U);
    }
    std::ranges::reverse(lamps);
    auto turned = next();
    std::ranges::reverse(turned);
    EXPECT_EQ(turned, first) << "The order says nothing.";
    std::ranges::reverse(lamps);

    lamps[1].pos.z += 0.1F;  // Somebody carries it.
    lamps[2].power = 3.0F;
    const auto moved = next();
    EXPECT_EQ(moved[0], first[0]);
    EXPECT_EQ(moved[2], first[2]);
    EXPECT_EQ(moved[3], first[3]);

    lamps.push_back({.pos = {0, 3, 2}, .shadow = true});
    const auto more = next();
    EXPECT_TRUE(std::ranges::equal(std::span{more}.first(4), moved));
}
