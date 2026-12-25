#include "../../../TestUtils.h"
#include "mle/lighting/CascadeMath.h"

using namespace mle::cascades;

namespace {
constexpr std::array QUALITIES{GiQuality::LOW, GiQuality::MEDIUM, GiQuality::HIGH};

Layout layoutOf(const Layout::CI& ci, GiQuality quality = GiQuality::MEDIUM) {
    const auto ret = Layout::make(Settings::of(quality), ci);
    EXPECT_TRUE(ret.has_value()) << ci.visible.x << "x" << ci.visible.y;
    return ret.value_or(Layout{});
}

/// Whether a place of the small pictures has a probe on each side.
bool isBetweenProbes(const Level& level, vec2f place) {
    const vec2f from = vec2f{level.first} + 0.5F;
    const vec2f to = from + (vec2f{level.size - 1U} * as<f32>(level.spacing));
    return place.x >= from.x && place.y >= from.y && place.x <= to.x && place.y <= to.y;
}
}  // namespace

TEST(CascadeMath, EachQualityIsValidAndEachBadNumberIsAnError) {
    for (const GiQuality quality : QUALITIES) {
        EXPECT_EQ(Settings::of(quality).validate(), Result::OK);
    }
    for (const Settings bad :
         {Settings{.spacing = 0}, Settings{.spacing = 17}, Settings{.dirs = 0}, Settings{.dirs = 20}, Settings{.dirs = 72}, Settings{.reach = 5.9F},
          Settings{.reach = 129.0F}, Settings{.reach = std::nanf("")}, Settings{.levels = 0}, Settings{.levels = MAX_LEVELS + 1}}) {
        EXPECT_EQ(bad.validate(), Result::OUT_OF_RANGE) << bad.spacing << " " << bad.dirs << " " << bad.reach << " " << bad.levels;
        EXPECT_FALSE(Layout::make(bad, {.visible = {640, 360}}).has_value());
    }
}

TEST(CascadeMath, PicturesThatAreTooSmallOrTooLargeAreErrors) {
    const Settings settings;
    for (const vec2u good : {vec2u{64, 64}, vec2u{7680, 4320}, vec2u{4320, 7680}, vec2u{64, 7680}}) {
        EXPECT_TRUE(Layout::make(settings, {.visible = good}).has_value()) << good.x << "x" << good.y;
    }
    for (const vec2u bad : {vec2u{0, 0}, vec2u{63, 64}, vec2u{1920, 63}, vec2u{7681, 4320}, vec2u{4400, 4400}}) {
        EXPECT_FALSE(Layout::make(settings, {.visible = bad}).has_value()) << bad.x << "x" << bad.y;
    }
    EXPECT_TRUE(Layout::make(settings, {.visible = {640, 360}, .guard = 360}).has_value());
    EXPECT_FALSE(Layout::make(settings, {.visible = {640, 360}, .guard = 361}).has_value());
}

TEST(CascadeMath, ProbesAreAroundEveryPixelAndAroundEachOther) {
    for (const vec2u size : {vec2u{64, 64}, vec2u{65, 999}, vec2u{480, 270}, vec2u{1366, 768}, vec2u{1920, 1080}, vec2u{2560, 1440}, vec2u{7680, 4320}}) {
        for (const u32 guard : {0U, 7U, 64U}) {
            for (const vec2i moved : {vec2i{0, 0}, vec2i{1, -2}, vec2i{-1003, 777}}) {
                const Layout layout = layoutOf({.visible = size, .guard = guard, .ground_moved = moved});
                const vec2f last = vec2f{layout.size} - 0.5F;
                for (const vec2u corner : {vec2u{0, 0}, vec2u{1, 0}, vec2u{0, 1}, vec2u{1, 1}}) {
                    const vec2f at = layout.toTexels(vec2f{guard + (corner * (size - 1U))} + 0.5F);
                    ASSERT_TRUE(at.x >= 0.0F && at.y >= 0.0F && at.x < as<f32>(layout.size.x) && at.y < as<f32>(layout.size.y));
                    // Without a guard band the grid can end with a probe on the last texel, and the last half of it has nothing further out
                    ASSERT_TRUE(isBetweenProbes(layout.level[0], glm::clamp(at, vec2f{0.5F}, last))) << size.x << "x" << size.y << " guard " << guard;
                }
                for (u32 i = 0; i + 1 < layout.levels; ++i) {
                    const Level& level = layout.level[i];
                    for (const vec2u corner : {vec2u{0, 0}, vec2u{1, 0}, vec2u{0, 1}, vec2u{1, 1}}) {
                        const vec2f probe = vec2f{level.texelOf(corner * (level.size - 1U), layout.size)} + 0.5F;
                        ASSERT_TRUE(isBetweenProbes(layout.level[i + 1], probe)) << size.x << "x" << size.y << " guard " << guard << " level " << i;
                    }
                }
            }
        }
    }
}

TEST(CascadeMath, ProbesStickToTheGround) {
    for (const GiQuality quality : QUALITIES) {
        const Layout still = layoutOf({.visible = {1920, 1080}, .guard = 64}, quality);
        ASSERT_EQ(still.texel, 4);
        for (i32 moved = -100; moved <= 100; ++moved) {
            const Layout layout = layoutOf({.visible = {1920, 1080}, .guard = 64, .ground_moved = {moved, -3 * moved}}, quality);
            for (u32 i = 0; i < layout.levels; ++i) {
                // The pixel of a probe, seen from the ground that moves
                const auto place_of = [&](const Layout& l, vec2i m) { return (l.level[i].first * as<i32>(l.texel)) - l.shift - m; };
                const vec2i way = place_of(layout, {moved, -3 * moved}) - place_of(still, {0, 0});
                const auto cell = as<i32>(layout.level[i].spacing * layout.texel);
                ASSERT_TRUE(way.x % cell == 0 && way.y % cell == 0) << "level " << i << " moved " << moved;
            }
        }
    }
}

TEST(CascadeMath, LargePicturesDontGetMoreProbes) {
    const auto probes = [](vec2u size) { return as<f32>(layoutOf({.visible = size, .guard = 0}).level[0].probes()); };
    const f32 usual = probes({1920, 1080});
    for (const vec2u size : {vec2u{1280, 720}, vec2u{2560, 1440}, vec2u{3840, 2160}, vec2u{7680, 4320}, vec2u{3440, 1440}, vec2u{5120, 1440}}) {
        EXPECT_LT(probes(size), 1.7F * usual) << size.x << "x" << size.y;
        EXPECT_GT(probes(size), 0.6F * usual) << size.x << "x" << size.y;
    }
    EXPECT_EQ(Layout::texelFor({1920, 1080}), 4);
    EXPECT_EQ(Layout::texelFor({2560, 1440}), 5);
    EXPECT_EQ(Layout::texelFor({3840, 2160}), 8);
}

TEST(CascadeMath, StepsCoverTheWholeRayAndLookIntoTheMiddleOfATexel) {
    // On the border between two texels rounding would decide which one it is, and each graphics card rounds in its own way
    const Layout layout = layoutOf({.visible = {1920, 1080}, .guard = 64});
    for (const Level& level : layout.all()) {
        for (const f32 place : {200.125F, 200.375F, 200.5F, 200.625F, 200.875F}) {
            for (const f32 move : {1.0F, -1.0F, 0.9F, -0.83F, 0.7072F, -0.7072F}) {
                Walk walk{level, place, move, 1.0F / std::abs(move)};
                f32 covered = walk.u - (0.5F * walk.length);
                EXPECT_LE(covered, std::max(level.begin, 1.0F) + 1.5F);
                for (; walk.u < 180.0F; walk.next()) {
                    ASSERT_NEAR(walk.u - (0.5F * walk.length), covered, 1e-3F) << "a gap";
                    covered = walk.u + (0.5F * walk.length);
                    const f32 at = place + (move * walk.look());
                    ASSERT_NEAR(at - std::floor(at), 0.5F, 0.3F) << "step at " << walk.u << " from " << place << " by " << move;
                    ASSERT_LE(std::abs(walk.look() - walk.u), 0.5F * walk.length) << "outside of the step";
                }
            }
        }
    }
}

TEST(CascadeMath, TheMipsOfTheAirHaveNoRest) {
    // Halves are rounded down, and that would lose the last column
    for (const vec2u size : {vec2u{64, 64}, vec2u{161, 91}, vec2u{1920, 1080}, vec2u{3440, 1440}, vec2u{7680, 4320}}) {
        for (const u32 guard : {0U, 24U, 64U}) {
            const Layout layout = layoutOf({.visible = size, .guard = guard});
            const vec2u air = layout.airSize();
            EXPECT_EQ(air % (1U << (AIR_MIPS - 1)), vec2u(0)) << size.x << "x" << size.y;
            EXPECT_TRUE(air.x >= layout.size.x && air.y >= layout.size.y && air.x < layout.size.x + 16 && air.y < layout.size.y + 16);
        }
    }
}

TEST(CascadeMath, TwoCascadesShareEachLightCompletely) {
    const Layout layout = layoutOf({.visible = {1920, 1080}});
    for (u32 i = 0; i + 1 < layout.levels; ++i) {
        const Level& level = layout.level[i];
        for (u32 n = 1; n < 500; ++n) {
            const f32 distance = 2.0F * level.reach * as<f32>(n) / 500.0F;
            ASSERT_NEAR(share(level, distance) + restAfter(level, distance, 0.01F), 1.0F, 1e-3F) << distance;
            // A wide light, in many small parts
            f32 rest = 0.0F;
            for (u32 k = 0; k < 100; ++k) {
                rest += (1.0F - share(level, distance - 6.0F + (12.0F * (as<f32>(k) + 0.5F) / 100.0F))) / 100.0F;
            }
            ASSERT_NEAR(restAfter(level, distance, 6.0F), rest, 2e-3F) << distance;
        }
        EXPECT_LE(layout.level[i + 1].begin, level.ramp_from) << "no gap between the rays of two cascades";
        EXPECT_GT(level.end, level.ramp_to);
        EXPECT_EQ(layout.level[i + 1].group * layout.level[i + 1].dirs, level.group * level.dirs) << "threads of a group";
    }
    const Level& last = layout.level[layout.levels - 1];
    EXPECT_EQ(share(last, 5000.0F), 1.0F);
    EXPECT_EQ(restAfter(last, 5000.0F, 10.0F), 0.0F);
}

TEST(CascadeMath, LightsOfOneSlotBelongTogether) {
    const Level level = layoutOf({.visible = {1920, 1080}}).level[1];
    const f32 far = level.near_until + 1.0F;
    EXPECT_EQ(slotOf(level, -0.01F, far), 0);
    EXPECT_EQ(slotOf(level, -0.01F, 1.0F), 0);
    EXPECT_EQ(slotOf(level, 0.1F, far), 1);
    EXPECT_EQ(slotOf(level, 0.2F, far), 2);
    EXPECT_EQ(slotOf(level, 0.1F, level.near_until - 1.0F), 3);
    EXPECT_GT(level.near_until, layoutOf({.visible = {1920, 1080}}).level[0].ramp_to);
}

TEST(CascadeMath, WhatThePictureLacksOfALightComesFromTheList) {
    const vec2u size{200, 100};
    EXPECT_NEAR(outsideShare({100.0F, 50.0F}, 3.0F, size), 0.0F, 1e-5F);
    EXPECT_NEAR(outsideShare({-20.0F, 50.0F}, 3.0F, size), 1.0F, 1e-5F);
    EXPECT_NEAR(outsideShare({100.0F, 130.0F}, 3.0F, size), 1.0F, 1e-5F);
    for (const vec2f place : {vec2f{4.0F, 50.0F}, vec2f{197.0F, 97.0F}, vec2f{-2.0F, 1.0F}}) {
        f32 inside = 0.0F;
        for (u32 i = 0; i < 1600; ++i) {
            const vec2f at = place - 5.0F + ((vec2f{i % 40, i / 40} + 0.5F) * 0.25F);
            inside += insideShare(at.x) * insideShare(200.0F - at.x) * insideShare(at.y) * insideShare(100.0F - at.y) / 1600.0F;
        }
        EXPECT_NEAR(outsideShare(place, 5.0F, size), 1.0F - inside, 2e-3F) << place.x << " " << place.y;
    }
}

TEST(CascadeMath, MipsOfGlowingAirChangeWithoutAStep) {
    const Level level = layoutOf({.visible = {1920, 1080}}).level[0];
    f32 last = 0.0F;
    for (u32 n = 20; n < 1000; ++n) {
        const f32 distance = 0.05F * as<f32>(n);
        const u32 mip = airMip(level, distance);
        ASSERT_LE(mip, AIR_MIPS - 2);
        const f32 all = as<f32>(mip) + airMix(level, distance, mip);
        ASSERT_GE(all, last - 1e-4F) << distance;
        ASSERT_LT(all, last + 0.15F) << distance;
        last = all;
    }
    EXPECT_GT(last, 1.0F);
}

TEST(CascadeMath, ProbesBehindASurfaceHardlyCount) {
    EXPECT_EQ(planeWeight(0.0F), 1.0F);
    EXPECT_LT(planeWeight(-0.5F), 0.1F * planeWeight(0.5F));
    EXPECT_GT(planeWeight(-1000.0F), 0.0F) << "the sum of all weights must not be 0";
}

TEST(CascadeMath, MemoryStaysSmall) {
    const auto mib = [](GiQuality quality) { return as<f64>(layoutOf({.visible = {1920, 1080}, .guard = 64}, quality).bytes()) / 1024.0 / 1024.0; };
    EXPECT_NEAR(mib(GiQuality::LOW), 10.2, 0.3);
    EXPECT_NEAR(mib(GiQuality::MEDIUM), 17.2, 0.3);
    EXPECT_NEAR(mib(GiQuality::HIGH), 39.9, 0.3);
}
