#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "Stage.h"
#include "mle/core/Allocations.h"
#include "mle/utils/RNG.h"

namespace {
constexpr vec3f UP{0.0F, 0.0F, 1.0F};
constexpr f32 STRAIGHT_DOWN = std::numbers::pi_v<f32> / 2.0F;

/// Nothing shines.
Daylight dark() {
    return {.sun_power = 0.0F, .sky_power = 0.0F};
}
/// One color for all three channels
Look grey(f32 albedo) {
    return {.albedo = vec3f{albedo}};
}
/// The flat ground in the middle of the picture, seen from above
vec4f middleOf(const Look& look, const Shot& shot) {
    Stage stage;
    stage.ground(look);
    const auto photo = photograph(stage, shot);
    return photo.at(photo.size / 2U);
}

void expectColor(vec3f got, vec3f expected, f32 part, const std::string& what = "") {
    for (i32 i = 0; i < 3; ++i) {
        EXPECT_NEAR(got[i], expected[i], (expected[i] * part) + 1e-4F) << "channel " << i << " " << what;
    }
}

vec3f randomDirection(RNG& rng) {
    const f32 z = rng.rngf(-1.0F, 1.0F);
    const f32 angle = rng.rngf(0.0F, 2.0F * std::numbers::pi_v<f32>);
    return vec3f{vec2f{std::cos(angle), std::sin(angle)} * std::sqrt(1.0F - (z * z)), z};
}
}  // namespace

// The numbers that artists rely on: with the power 1, a card looks as bright as it is.
TEST(DirectLight, GreyCardInTheSun) {
    Shot shot{.camera = gameCamera({}, STRAIGHT_DOWN), .day = dark()};
    shot.day.sun_power = 1.0F;
    EXPECT_NEAR(middleOf(grey(0.18F), shot).x, 0.18F, 0.18F * 0.04F);
    const f32 straight = middleOf(grey(0.18F), shot).x;
    shot.day.sun_dir = {std::sin(glm::radians(60.0F)), 0.0F, std::cos(glm::radians(60.0F))};
    EXPECT_NEAR(middleOf(grey(0.18F), shot).x, straight * 0.5F, 0.18F * 0.02F);
}

TEST(DirectLight, LampGetsDarkerWithTheSquareOfTheDistance) {
    Shot shot{.camera = gameCamera({}, STRAIGHT_DOWN), .day = dark()};
    for (const f32 distance : {1.0F, 2.0F, 4.0F}) {
        shot.lamps = {{.pos = {0.0F, 0.0F, distance}, .power = 3.0F, .reach = 100.0F}};
        EXPECT_NEAR(middleOf(grey(0.5F), shot).x, 0.5F * 3.0F / (distance * distance), 0.04F * 3.0F / (distance * distance)) << distance;
    }
    shot.lamps.front().reach = 4.0F;
    EXPECT_EQ(middleOf(grey(0.5F), shot).x, 0.0F) << "this is where it ends";
}

TEST(DirectLight, WhiteWallInAmbientLight) {
    Stage stage;
    stage.box({0.0F, 1.0F, 0.0F}, {50.0F, 1.0F, 50.0F}, grey(1.0F));
    Shot shot{.camera = Camera::lookAt({0.0F, -10.0F, 0.0F}, {}), .day = dark()};
    shot.day.sky_color = Color{"#ff8040"};
    shot.day.sky_power = 0.5F;
    shot.day.ground_color = Color{"#204080"};
    shot.day.ground_power = 2.0F;
    const auto photo = photograph(stage, shot);
    // Half of what it sees is sky. The colors are sRGB: 0x80 is 0.2159 in linear numbers, 0x40 is 0.0513, and 0x20 is 0.0144.
    const vec3f expected = 0.5F * ((0.5F * vec3f{1.0F, 0.2159F, 0.0513F}) + (2.0F * vec3f{0.0144F, 0.0513F, 0.2159F}));
    expectColor(vec3f{photo.at(photo.size / 2U)}, expected, 0.002F);

    expectColor(vec3f{middleOf({.albedo = vec3f{1.0F}, .occlusion = 0.2F}, shot)}, 0.2F * 0.5F * vec3f{1.0F, 0.2159F, 0.0513F}, 0.01F, "flat ground, occluded");
}

TEST(DirectLight, SmokeGetsTheAverageOfAllDirections) {
    std::vector<LightProbe> probes;
    for (const vec3f normal : {UP, -UP, vec3f{1.0F, 0.0F, 0.0F}, vec3f{-1.0F, 0.0F, 0.0F}, vec3f{0.0F, 1.0F, 0.0F}, vec3f{0.0F, -1.0F, 0.0F}}) {
        probes.push_back(
            {.pos = {}, .normal = normal, .to_eye = UP, .to_light = UP, .albedo = vec3f{1.0F}, .roughness = 1.0F, .metal = 0.0F, .occlusion = 1.0F});
    }
    const auto results = probeLight({}, {.day = {.sky_power = 0.6F, .ground_color = Color::RED, .ground_power = 0.3F}}, probes);
    vec3f sum{0.0F};
    for (const auto& result : results) {
        sum += result.ambient / 6.0F;
    }
    expectColor(results.front().fluence, sum, 1e-4F);
    expectColor(sum, {0.45F, 0.3F, 0.3F}, 1e-4F);
}

TEST(DirectLight, EmissionIsWhatTheCameraSees) {
    Shot shot{.day = dark()};
    const vec3f bright{4.0F, 1'000.0F, 0.0001F};
    expectColor(vec3f{middleOf({.albedo = vec3f{1.0F}, .emission = bright}, shot)}, bright, 0.02F);
}

// The lamp and the ball around it belong together: at the surface of the ball, a white card is as bright as the ball.
TEST(DirectLight, AGlowingBallLooksLikeItsLamp) {
    const Lamp lamp{.pos = {0.0F, 0.0F, 3.0F}, .color = Color{"#ffa040"}, .power = 0.8F, .reach = 100.0F, .size = 0.4F};
    Shot shot{.camera = gameCamera({}, STRAIGHT_DOWN), .day = dark(), .lamps = {lamp}};
    // From a sphere with the radiance L and the radius r, a card that faces it gets L * pi * (r / d)^2, and shows it as L * (r / d)^2.
    const vec3f expected = lamp.emission() * std::pow(lamp.size / 3.0F, 2.0F);
    expectColor(vec3f{middleOf(grey(1.0F), shot)}, expected, 0.04F);
}

// Every part of the light alone, and then all of them together.
TEST(DirectLight, NothingIsCountedTwice) {
    Stage stage;
    stage.ground({.albedo = {0.5F, 0.4F, 0.3F}, .emission = {0.02F, 0.0F, 0.1F}, .glow = 0.5F, .roughness = 0.4F});
    stage.ball({0.0F, 0.0F, 1.0F}, vec3f{1.0F}, {.albedo = {0.2F, 0.6F, 0.9F}, .emission = {0.0F, 0.3F, 0.0F}, .glow = 0.0F, .roughness = 0.3F, .metal = 0.5F});
    Stage black;  // The same without emission
    black.ground({.albedo = {0.5F, 0.4F, 0.3F}, .roughness = 0.4F});
    black.ball({0.0F, 0.0F, 1.0F}, vec3f{1.0F}, {.albedo = {0.2F, 0.6F, 0.9F}, .roughness = 0.3F, .metal = 0.5F});

    Shot all{.day = {.sun_dir = {0.5F, -0.3F, 0.8F}, .sun_power = 0.7F, .sky_power = 0.3F, .ground_color = Color{"#804020"}, .ground_power = 0.4F},
             .lamps = {{.pos = {2.0F, -1.0F, 1.5F}, .color = Color{"#ff8020"}, .power = 2.0F}},
             .shadow = true};
    Shot nothing{.day = dark()};
    Shot sun{.day = all.day, .shadow = true};
    sun.day.sky_power = sun.day.ground_power = 0.0F;
    Shot sky{.day = all.day};
    sky.day.sun_power = 0.0F;
    Shot lamp{.day = dark(), .lamps = all.lamps};

    const auto together = photograph(stage, all);
    const std::vector parts = {photograph(stage, nothing), photograph(black, sun), photograph(black, sky), photograph(black, lamp)};
    const auto ball = together.pixelOf(all, {0.0F, 0.0F, 2.0F});
    const auto ground = together.pixelOf(all, {4.0F, -2.0F, 0.0F});
    for (const vec2u pixel : {ball, ground, vec2u{3, 5}}) {
        vec3f lit{0.0F};
        vec3f source{0.0F};
        for (const auto& part : parts) {
            lit += vec3f{part.at(pixel)};
            source += part.sourceAt(pixel);
        }
        expectColor(vec3f{together.at(pixel)}, lit, 0.005F);
        expectColor(together.sourceAt(pixel), source, 0.05F);  // This format has few bits.
    }
    expectColor(parts[0].sourceAt(ground), vec3f{0.01F, 0.0F, 0.05F}, 0.05F, "half of the emission");
    EXPECT_EQ(parts[0].sourceAt(ball), vec3f{0.0F}) << "it glows only for the camera";
    EXPECT_EQ(parts[2].sourceAt(ground), vec3f{0.0F}) << "ambient light is not light from a source";
}

// The source of indirect light is the same from everywhere, without reflections.
TEST(DirectLight, TheSourceIsDiffuse) {
    Stage stage;
    stage.ground({.albedo = {0.5F, 0.2F, 0.8F}, .roughness = 0.0F, .metal = 0.25F});
    const Shot shot{.day = {.sun_dir = {0.0F, 1.0F, 1.0F}, .sun_power = 2.0F}};
    for (const f32 pitch : {0.8F, 1.1F, 1.5F}) {
        Shot other = shot;
        other.camera = gameCamera({}, pitch);
        const auto photo = photograph(stage, other);
        expectColor(photo.sourceAt(photo.size / 2U), vec3f{0.5F, 0.2F, 0.8F} * (0.75F * 2.0F * std::sqrt(0.5F)), 0.03F);
    }
}

TEST(DirectLight, BrdfAgreesWithTheFormulas) {
    RNG rng{7};
    std::vector<LightProbe> probes;
    probes.reserve(1'000);
    for (u32 i = 0; i < 1'000; ++i) {
        probes.push_back({
            .pos = {},
            .normal = randomDirection(rng),
            .to_eye = randomDirection(rng),
            .to_light = randomDirection(rng),
            .albedo = {rng.rngf(), rng.rngf(), rng.rngf()},
            .roughness = rng.rngf(),
            .metal = i % 2 == 0 ? rng.rngf() : 0.0F,
            .occlusion = 1.0F,
        });
    }
    const auto results = probeLight({}, {.day = dark()}, probes);
    u32 lit = 0;
    for (usize i = 0; i < probes.size(); ++i) {
        const auto& p = probes[i];
        const auto expected = referenceBrdf({.albedo = p.albedo, .roughness = p.roughness, .metal = p.metal}, p.normal, p.to_light, p.to_eye);
        expectColor(results[i].one_light, expected, 0.002F, fmt::format("probe {}, roughness {}", i, p.roughness));
        lit += expected.x > 0.0F ? 1 : 0;
    }
    EXPECT_GT(lit, 400U);
}

// All light that a white surface sends back, from every direction it can come from. The reference is the one that the test above trusts.
TEST(DirectLight, NoSurfaceSendsBackMoreThanItGets) {
    constexpr u32 STEPS = 64;
    for (const f32 roughness : {0.0F, 0.1F, 0.2F, 0.35F, 0.5F, 0.75F, 1.0F}) {
        for (const f32 metal : {0.0F, 1.0F}) {
            for (const f32 cosine : {0.05F, 0.1F, 0.2F, 0.4F, 0.7F, 1.0F}) {
                const vec3f to_eye{std::sqrt(1.0F - (cosine * cosine)), 0.0F, cosine};
                // Around the reflection the light changes quickly, so the directions are the ones of random mirrors in the surface.
                f64 sum = 0.0;
                const f64 alpha2 = std::pow(std::max(roughness, 0.1F), 4.0);
                for (u32 i = 0; i < STEPS * STEPS; ++i) {
                    // Half of them from mirrors, the other half evenly over the sky like a white card sees it
                    const f64 u = (as<f64>(i / STEPS) + 0.5) / STEPS;
                    const f64 angle = 2.0 * std::numbers::pi * (as<f64>(i % STEPS) + 0.5) / STEPS;
                    const auto at = [&](f64 cos2) { return vec3f{vec3d{vec2d{std::cos(angle), std::sin(angle)} * std::sqrt(1.0 - cos2), std::sqrt(cos2)}}; };
                    const auto chance = [&](vec3f l) {  // Of a direction, with both together
                        const vec3d h = glm::normalize(vec3d{l} + vec3d{to_eye});
                        const f64 d = alpha2 / (std::numbers::pi * std::pow((h.z * h.z * (alpha2 - 1.0)) + 1.0, 2.0));
                        return 0.5 * ((d * h.z / (4.0 * glm::dot(h, vec3d{to_eye}))) + (as<f64>(l.z) / std::numbers::pi));
                    };
                    const vec3f mirror = at((1.0 - u) / (1.0 + ((alpha2 - 1.0) * u)));
                    for (const vec3f l : {(2.0F * glm::dot(mirror, to_eye) * mirror) - to_eye, at(1.0 - u)}) {
                        if (l.z > 0.0F) {
                            sum +=
                                referenceBrdf({.albedo = vec3f{1.0F}, .roughness = roughness, .metal = metal}, UP, l, to_eye).x / std::numbers::pi / chance(l);
                        }
                    }
                }
                sum /= 2.0 * STEPS * STEPS;
                EXPECT_LT(sum, 1.006) << "roughness " << roughness << ", metal " << metal << ", cosine " << cosine;
                EXPECT_GT(sum, metal > 0.0F ? 0.3 : 0.7) << "roughness " << roughness << ", metal " << metal << ", cosine " << cosine;
            }
        }
    }
}

TEST(DirectLight, ImpossibleSurfacesStayNumbers) {
    std::vector<LightProbe> probes;
    const std::vector<vec3f> directions = {UP, -UP, {1.0F, 0.0F, 0.0F}, {-1.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, glm::normalize(vec3f{1.0F, 0.0F, 1e-6F})};
    for (const f32 roughness : {0.0F, 1.0F}) {
        for (const vec3f normal : directions) {
            for (const vec3f to_eye : directions) {
                for (const vec3f to_light : directions) {
                    for (const f32 metal : {0.0F, 1.0F}) {
                        probes.push_back({.pos = {},
                                          .normal = normal,
                                          .to_eye = to_eye,
                                          .to_light = to_light,
                                          .albedo = vec3f{1.0F},
                                          .roughness = roughness,
                                          .metal = metal,
                                          .occlusion = 1.0F});
                    }
                }
            }
        }
    }
    // One lamp is exactly at the place, and the sun shines along the ground.
    const Shot shot{.day = {.sun_dir = {1.0F, 0.0F, 0.0F}}, .lamps = {{.pos = {}}, {.pos = {0.0F, 0.0F, 1e-3F}, .size = 0.0F}}, .shadow = true};
    for (const auto& result : probeLight({}, shot, probes)) {
        EXPECT_NEAR(glm::length(result.normal), 1.0F, 1e-5F);
        for (const vec3f color : {result.one_light, result.direct, result.ambient}) {
            EXPECT_TRUE(glm::all(glm::greaterThanEqual(color, vec3f{0.0F})) && glm::all(glm::lessThan(color, vec3f{1e9F}))) << fmt::format("{}", color);
        }
    }
}

// One wrong number of a game must not make everything black.
TEST(DirectLight, ImpossibleDaysChangeNothingElse) {
    const f32 no = nan<f32>();
    const f32 all = inf<f32>();
    const Look look{.albedo = vec3f{0.5F}, .emission = vec3f{1.0F}};
    const std::vector<Daylight> days = {
        {.sun_power = no, .sky_power = 0.2F},
        {.sun_color = Color{no, 1.0F, 1.0F}, .sun_power = 0.0F, .sky_power = 0.2F},
        {.sun_power = 0.0F, .sky_power = no, .ground_power = no},
        {.sun_dir = {0.0F, 0.0F, all}, .sun_power = 0.5F},
        {.sun_dir = {no, 0.0F, 1.0F}, .sun_power = 0.5F},
        {.sun_color = Color::RED, .sun_power = all, .sky_power = 0.0F},
    };
    for (usize i = 0; i < days.size(); ++i) {
        for (const bool shadow : {false, true}) {
            const auto seen = middleOf(look, {.day = days[i], .shadow = shadow});
            EXPECT_TRUE(glm::all(glm::greaterThanEqual(vec3f{seen}, vec3f{0.99F}))) << i << fmt::format(" {}", seen);
        }
    }
    EXPECT_NEAR(middleOf(look, {.day = days[3], .shadow = true}).x, middleOf(look, {.day = {.sun_power = 0.5F}}).x, 0.01F) << "the sun is above";
}

// The whole picture against the slow one, with everything that a surface can look like
TEST(DirectLight, EveryPixelIsRight) {
    const auto stage = Stage::random(9);
    Shot shot{.day = {.sun_dir = {0.4F, -0.5F, 0.9F},
                      .sun_color = Color{"#fff0c0"},
                      .sun_power = 0.9F,
                      .sky_color = Color{"#a0c0ff"},
                      .sky_power = 0.3F,
                      .ground_color = Color{"#806040"},
                      .ground_power = 0.2F},
              .shadow = true,
              .heights = {0.0F, 4.0F}};
    RNG rng{10};
    for (u32 i = 0; i < 40; ++i) {
        shot.lamps.push_back({.pos = {rng.rngf(-20.0F, 20.0F), rng.rngf(-12.0F, 12.0F), rng.rngf(0.5F, 3.0F)},
                              .color = Color{rng.rngf(), rng.rngf(), rng.rngf()},
                              .power = rng.rngf(0.1F, 2.0F),
                              .reach = rng.rngf(1.0F, 9.0F)});
    }
    const vec3f to_sun = glm::normalize(shot.day.sun_dir);
    for (const auto& ci : SIZES) {
        shot.view = ci;
        const auto photo = photograph(stage, shot);
        ASSERT_EQ(photo.size, ci.visible + (2U * ci.guard));
        u32 edges = 0;
        for (u32 i = 0; i < photo.lit.size(); i += 11) {
            const vec2f pixel = vec2f{i % photo.size.x, i / photo.size.x} + 0.5F - as<f32>(ci.guard);  // NOLINT(bugprone-integer-division)
            const auto hit = stage.trace(shot.camera.ray(pixel, vec2f{ci.visible}));
            ASSERT_NE(hit.shape, nullptr);
            const vec3f start = hit.pos + (hit.normal * 0.07F);
            const f32 sun = stage.trace({start, to_sun}).shape != nullptr ? 0.0F : 1.0F;
            const Look look = lookOf(*hit.shape);
            const vec3f to_eye = glm::normalize(shot.camera.pos - hit.pos);
            const vec3f around = glm::mix(lightColor(shot.day.ground_color, shot.day.ground_power), lightColor(shot.day.sky_color, shot.day.sky_power),
                                          0.5F + (0.5F * hit.normal.z));
            const vec3f lit = look.emission + referenceLight(look, hit.pos, hit.normal, to_eye, shot, sun) + (look.albedo * look.occlusion * around);
            edges += glm::distance(vec3f{photo.lit[i]}, lit) > (0.03F * glm::length(lit)) + 0.002F ? 1 : 0;
            ASSERT_EQ(photo.lit[i].w, 1.0F);
        }
        // Edges of things and the soft ones of shadows. The rest has to be right.
        EXPECT_LT(edges, photo.lit.size() / 11 / 25) << fmt::format("{}", photo.size);
    }
}

// What is around the visible part must not change it.
TEST(DirectLight, TheGuardBandChangesNothing) {
    const auto stage = Stage::random(4);
    Shot shot{.view = {.visible = {120, 67}}, .lamps = {{.pos = {-17.0F, 3.0F, 2.0F}, .power = 3.0F}, {.pos = {3.0F, 2.0F, 2.0F}}}};
    const auto without = photograph(stage, shot);
    shot.view.guard = 40;
    const auto with = photograph(stage, shot);
    u32 different = 0;
    for (u32 y = 0; y < without.size.y; ++y) {
        for (u32 x = 0; x < without.size.x; ++x) {
            const vec4f a = without.at({x, y});
            different += glm::distance(a, with.at(vec2u{x, y} + 40U)) > 0.01F * glm::length(a) ? 1 : 0;
        }
    }
    EXPECT_LE(different, 5U) << "only at edges, where one of the two rays can miss something";
}

// For whoever has better light from all around
TEST(DirectLight, CanLeaveOutTheAmbientLight) {
    Stage stage;
    stage.ground({.albedo = {1.0F, 0.5F, 0.25F}, .occlusion = 0.5F, .emission = {0.0F, 0.0F, 0.25F}});
    Shot shot{.day = {.sun_power = 0.0F, .sky_power = 1.0F}};
    EXPECT_NEAR(photograph(stage, shot).at({80, 45}).r, 0.5F, 0.01F);
    shot.ambient = false;
    const vec4f without = photograph(stage, shot).at({80, 45});
    EXPECT_EQ(without.r, 0.0F);
    EXPECT_NEAR(without.b, 0.25F, 0.01F);
}

TEST(DirectLight, WhereNothingIsThePictureIsTransparent) {
    Stage stage;
    stage.ball({}, vec3f{2.0F});
    const auto photo = photograph(stage, {});
    EXPECT_EQ(photo.at({0, 0}), vec4f{0.0F});
    EXPECT_EQ(photo.at(photo.size / 2U).w, 1.0F);
}

TEST(DirectLight, CostsNothingThatNobodyWants) {
    Stage stage;
    stage.ground();
    GraphCache cache;
    DirectLight direct;
    const auto view = viewData(gameCamera(), {.visible = {64, 64}});
    const std::vector<Lamp> lamps(300);
    Daylight day;
    const auto frame = [&](bool shadow, bool source, bool used) {
        runGraph(cache, [&](Graph& g) {
            const auto gbuffer = stage.draw(g, view);
            const auto sun = shadow ? std::optional{stage.cast(g, view, {})} : std::nullopt;
            const auto out = direct.draw(g, {.gbuffer = gbuffer, .view = view, .day = day, .lamps = lamps, .shadow = sun, .source = source});
            EXPECT_EQ(out.source.has_value(), source);
            if (used) {
                g.compute("Use").sample(out.lit).keep().run([](Pass&) {});
            }
        });
        return cache.plan_.steps.size();
    };
    EXPECT_EQ(frame(true, true, false), 0U);
    EXPECT_EQ(frame(false, false, true), 3U);
    const u64 without = cache.memory();
    EXPECT_EQ(frame(true, true, true), 4U);
    EXPECT_GE(cache.memory(), without + (u64{2048} * 2048 * 4) + (u64{64} * 64 * 4));
    day.sun_power = 0.0F;
    EXPECT_EQ(frame(true, false, true), 3U) << "in the night, the sun throws no shadows";
}

TEST(DirectLight, NeedsNoNewMemoryEveryTime) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count.";
    }
    const WithoutGpu stopped;  // The validation layer needs a lot.
    const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::OFF}};
    const ServiceScope<Pipelines> pipelines_scope;
    Stage stage;
    stage.ground();
    GraphCache cache;
    DirectLight direct;
    const std::vector<Lamp> lamps(300);
    waitForPipelines();
    u32 before = 0;
    for (u32 i = 0; i < 20; ++i) {
        before = threadAllocations();
        const auto view = viewData(gameCamera({0.1F * as<f32>(i), 0.0F, 0.0F}), {.visible = {200, 100}});
        runGraph(cache, [&](Graph& g) {
            const auto gbuffer = stage.draw(g, view);
            const auto sun = stage.cast(g, view, {});
            const auto out = direct.draw(g, {.gbuffer = gbuffer, .view = view, .day = {}, .lamps = lamps, .shadow = sun, .source = true});
            g.compute("Use").sample(out.lit).keep().run([](Pass&) {});
        });
    }
    EXPECT_EQ(threadAllocations(), before);
}
