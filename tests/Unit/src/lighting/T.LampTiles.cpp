#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/lighting/GBuffer.h"
#include "mle/lighting/LampTiles.h"
#include "mle/utils/RNG.h"

namespace {
vec3f randomIn(RNG& rng, vec3f min, vec3f max) {
    const f32 x = rng.rngf(min.x, max.x);
    const f32 y = rng.rngf(min.y, max.y);
    return {x, y, rng.rngf(min.z, max.z)};
}
ViewData viewFrom(f32 pitch, f32 distance, vec2u visible, u32 guard = 0) {
    return viewData(Camera::lookAt(distance * vec3f{0.0F, -std::cos(pitch), std::sin(pitch)}, {}), {.visible = visible, .guard = guard});
}
vec2u tileCount(const ViewData& view) {
    return (vec2u{view.size} + LAMP_TILE - 1U) / LAMP_TILE;
}
bool has(const LampTiles& tiles, usize tile, usize lamp) {
    return (tiles.tiles()[tile].lamps[lamp / 32] >> (lamp % 32) & 1U) != 0;
}
/// The place that is seen in a pixel, this far in front of the camera
vec3f placeIn(const ViewData& view, vec2f pixel, f32 depth) {
    return view.eye + (vec3f{view.view_proj_inv * vec4f{(pixel / view.size * 2.0F) - 1.0F, 0.0F, 1.0F}} * depth);
}
}  // namespace

// Every tile against every lamp, everywhere in the picture and in every depth
TEST(LampTiles, NoLampIsMissingAndFewAreForNothing) {
    RNG rng{11};
    LampTiles tiles;
    u64 marked = 0;
    u64 useful = 0;
    for (u32 scene = 0; scene < 100; ++scene) {
        const vec2u size{as<u32>(rng.rngf(64.0F, 900.0F)), as<u32>(rng.rngf(64.0F, 500.0F))};
        const auto view = viewFrom(rng.rngf(0.6F, 1.57F), rng.rngf(5.0F, 40.0F), size, scene % 3 == 0 ? 37 : 0);
        std::vector<Lamp> lamps(as<usize>(rng.rngf(1.0F, 80.0F)));
        for (auto& lamp : lamps) {
            // Some are behind the camera, or so close that their light gets to the eye.
            lamp = {.pos = randomIn(rng, {-30.0F, -30.0F, 0.0F}, {30.0F, 30.0F, 45.0F}), .reach = rng.rngf(0.05F, 12.0F)};
        }
        tiles.build(lamps, view);
        const vec2u count = tileCount(view);
        ASSERT_EQ(tiles.tiles().size(), tiles.lamps().empty() ? 0 : usize{count.x} * count.y);
        for (usize tile = 0; tile < tiles.tiles().size(); ++tile) {
            const vec2f corner = vec2f{as<u32>(tile) % count.x, as<u32>(tile) / count.x} * as<f32>(LAMP_TILE);
            const vec2f end = glm::min(corner + as<f32>(LAMP_TILE), view.size);
            std::vector<vec3f> rays;  // Through the tile
            rays.reserve(9);
            for (u32 i = 0; i < 9; ++i) {
                rays.push_back(placeIn(view, glm::mix(corner, end, vec2f{i % 3, i / 3} * 0.5F), 1.0F) - view.eye);
            }
            for (usize lamp = 0; lamp < tiles.lamps().size(); ++lamp) {
                const vec3f to_lamp = tiles.lamps()[lamp].pos - view.eye;
                const auto reaches = [&](vec3f ray) {
                    const f32 closest = std::max(glm::dot(ray, to_lamp) / glm::dot(ray, ray), 0.0F);
                    return glm::distance2(ray * closest, to_lamp) * tiles.lamps()[lamp].fade < 1.0F;
                };
                const bool needed = std::ranges::any_of(rays, reaches);
                ASSERT_TRUE(!needed || has(tiles, tile, lamp)) << "scene " << scene << ", tile " << tile << ", lamp " << lamp;
                marked += has(tiles, tile, lamp) ? 1 : 0;
                useful += needed ? 1 : 0;
            }
        }
        // Whoever is not in the list at all lights nothing that can be seen.
        for (const auto& lamp : lamps) {
            const bool listed = std::ranges::contains(tiles.lamps(), lamp.pos, &LampData::pos);
            for (u32 i = 0; !listed && i < 100; ++i) {
                const vec3f place = placeIn(view, {rng.rngf(0.0F, view.size.x), rng.rngf(0.0F, view.size.y)}, rng.rngf(0.0F, 60.0F));
                ASSERT_GE(glm::distance(place, lamp.pos), lamp.reach) << "scene " << scene;
            }
        }
    }
    EXPECT_GT(useful, 10'000U);
    EXPECT_LT(as<f64>(marked), 1.4 * as<f64>(useful));
}

// More lamps than places, and one of them gets brighter and brighter. Whoever has to go for it does so little by little.
TEST(LampTiles, WithTooManyLampsNoneOfThemPops) {
    RNG rng{12};
    const auto view = viewFrom(1.2F, 25.0F, {192, 108});
    std::vector<Lamp> all(300);
    for (auto& lamp : all) {
        lamp = {.pos = randomIn(rng, {-20.0F, -10.0F, 0.5F}, {20.0F, 10.0F, 3.0F}), .power = rng.rngf(0.5F, 2.0F), .reach = 6.0F};
    }
    LampTiles tiles;
    for (const usize count : {usize{MAX_LAMPS}, all.size() - 1}) {
        std::vector<Lamp> lamps(all.begin(), all.begin() + as<std::ptrdiff_t>(count));
        // Dark ones and those that are left out are the same.
        const auto brightness = [&] {
            tiles.build(lamps, view);
            std::vector<f32> ret(count);
            for (const auto& lamp : tiles.lamps()) {
                if (const auto it = std::ranges::find(all, lamp.pos, &Lamp::pos); it < all.begin() + as<std::ptrdiff_t>(count)) {
                    ret[as<usize>(it - all.begin())] = lamp.color.r / it->power;
                }
            }
            return ret;
        };
        auto before = brightness();
        EXPECT_GT(std::ranges::count(before, 1.0F), 220) << "most have all of their light";
        u32 changes = 0;
        lamps.push_back({.pos = {}, .reach = 6.0F});
        for (u32 step = 0; step < 430; ++step) {
            const f32 power = 1e-3F * std::pow(1.02F, as<f32>(step));  // Up to 5
            lamps.back().power = power;
            auto now = brightness();
            EXPECT_EQ(tiles.lamps().size(), MAX_LAMPS);
            for (usize i = 0; i < count; ++i) {
                ASSERT_NEAR(now[i], before[i], 0.08F) << "lamp " << i << " of " << count << " beside one with the power " << power;
                changes += now[i] != before[i] ? 1 : 0;
            }
            before = std::move(now);
        }
        EXPECT_GT(changes, 20U);
    }
}

TEST(LampTiles, TheLastPlacesGoToTheBrightLampsInTheMiddle) {
    const auto view = viewFrom(1.57F, 25.0F, {1920, 1080});
    std::vector<Lamp> lamps;
    lamps.reserve(400);
    for (u32 i = 0; i < 400; ++i) {
        lamps.push_back(
            {.pos = {(as<f32>(i % 40) - 19.5F) * 0.8F, (as<f32>(i / 40) - 4.5F) * 1.6F, 0.5F}, .reach = 4.0F});  // NOLINT(bugprone-integer-division)
    }
    LampTiles tiles;
    const auto seen = [&](vec3f pos) { return std::ranges::contains(tiles.lamps(), pos, &LampData::pos); };
    tiles.build(lamps, view);
    EXPECT_TRUE(seen(lamps[(5 * 40) + 20].pos));
    EXPECT_FALSE(seen(lamps[0].pos)) << "it is in a corner";
    lamps[0].power = 100.0F;
    tiles.build(lamps, view);
    EXPECT_TRUE(seen(lamps[0].pos));
}

TEST(LampTiles, LampsBehindTheCameraCostNothing) {
    LampTiles tiles;
    tiles.build(std::vector<Lamp>{{.pos = {0.0F, 0.0F, 31.0F}, .reach = 5.5F}}, viewFrom(1.57F, 25.0F, {640, 480}));
    EXPECT_TRUE(tiles.lamps().empty());
}

TEST(LampTiles, ManyEqualLampsAreNotDark) {
    const std::vector<Lamp> lamps(1'000);
    LampTiles tiles;
    tiles.build(lamps, viewFrom(1.2F, 25.0F, {640, 480}));
    EXPECT_EQ(tiles.lamps().size(), MAX_LAMPS);
    EXPECT_TRUE(std::ranges::all_of(tiles.lamps(), [](const LampData& lamp) { return lamp.color.r == 1.0F; }));
}

TEST(LampTiles, ImpossibleLampsAreLeftOut) {
    const f32 no = nan<f32>();
    const f32 all = inf<f32>();
    std::vector<Lamp> lamps(1);
    for (const f32 bad : {no, all, -all, 0.0F, -1.0F}) {
        lamps.push_back({.power = bad});
        lamps.push_back({.reach = bad});
    }
    lamps.push_back({.pos = {no, 0.0F, 0.0F}});
    lamps.push_back({.pos = {0.0F, all, 0.0F}});
    lamps.push_back({.color = Color{no, no, no}});
    lamps.push_back({.color = Color{1.0F, no, 1.0F}});
    lamps.push_back({.color = Color{1.0F, 1.0F, -all}});
    lamps.front().size = no;
    LampTiles tiles;
    tiles.build(lamps, viewFrom(1.2F, 25.0F, {640, 480}));
    ASSERT_EQ(tiles.lamps().size(), 1U);
    EXPECT_GT(tiles.lamps().front().size2, 0.0F);

    tiles.build({}, viewFrom(1.2F, 25.0F, {640, 480}));
    EXPECT_TRUE(tiles.lamps().empty() && tiles.tiles().empty());
}

TEST(LampTiles, AnEndlesslySmallLampGlowsLikeASmallOne) {
    const vec3f light = Lamp{.color = Color::RED, .size = 0.0F}.emission();
    EXPECT_FLOAT_EQ(light.r, 10'000.0F);
    EXPECT_EQ(light.g, 0.0F);
    EXPECT_FLOAT_EQ((Lamp{.power = 3.0F, .size = 0.5F}.emission().r), 12.0F);
}

TEST(LampTiles, AreBuiltWithoutNewMemory) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only debug builds count";
    }
    RNG rng{13};
    std::vector<Lamp> lamps(1'000);
    LampTiles tiles;
    u32 before = 0;
    for (u32 frame = 0; frame < 5; ++frame) {
        before = threadAllocations();
        for (auto& lamp : lamps) {
            lamp.pos = randomIn(rng, {-20.0F, -10.0F, 0.5F}, {20.0F, 10.0F, 3.0F});
        }
        tiles.build(lamps, viewFrom(1.2F, 25.0F, {1920, 1080}));
    }
    EXPECT_EQ(threadAllocations(), before);
}
