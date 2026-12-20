#include <cmath>
#include <vector>

#include "Stage.h"

// Whoever reads the images has to get what somebody else has put into them.
TEST(GBuffer, SurfacesComeBackAsTheyWere) {
    const auto pipeline = Pipelines::i().add<SurfacesPC>(ComputeCI{.name = "Surfaces", .shader = "shaders/read_surfaces.comp"});
    const auto stage = Stage::random(3);
    const auto camera = gameCamera({}, 1.0F);
    for (const auto& ci : SIZES) {
        const auto view = viewData(camera, ci);
        const vec2u size{view.size};
        const auto results = unwrap(Gpu::i().create(BufferCI{.name = "Results", .size = usize{size.x} * size.y * sizeof(SurfaceResult)}));
        GraphCache cache;
        runGraph(cache, [&](Graph& g) {
            const auto gbuffer = stage.draw(g, view);
            const auto to = g.import(*results);
            auto pass = g.compute("Surfaces");
            gbuffer.sample(pass);
            pass.write(to).run([=](Pass& p) {
                ViewData with_images = view;
                with_images.gbuffer = gbuffer.ids(p);
                p.view(with_images);
                p.bind(pipeline, {.results = p.addr(to)});
                p.dispatchPixels(size);
            });
        });
        const auto surfaces = readValues<SurfaceResult>(*results);
        u32 edges = 0;
        for (u32 i = 0; i < surfaces.size(); i += 7) {
            const auto& got = surfaces[i];
            const vec2f pixel = vec2f{i % size.x, i / size.x} + 0.5F - as<f32>(ci.guard);  // NOLINT(bugprone-integer-division)
            const auto hit = stage.trace(camera.ray(pixel, vec2f{ci.visible}));
            ASSERT_NE(hit.shape, nullptr);
            const auto& shape = *hit.shape;
            if (glm::distance(got.pos, hit.pos) > 0.002F || glm::distance(got.normal, hit.normal) > 0.1F) {
                ++edges;  // One of the two rays has just missed a side.
                continue;
            }
            const auto where = fmt::format("{} of {}", pixel, size);
            ASSERT_LT(glm::distance(got.normal, hit.normal), 0.012F) << where;
            ASSERT_LT(glm::distance(got.albedo, shape.albedo), 0.01F) << where;
            ASSERT_LT(glm::distance(got.emission, shape.emission), 0.03F * glm::length(shape.emission)) << where;
            ASSERT_NEAR(got.occlusion, shape.occlusion, 0.003F) << where;
            ASSERT_NEAR(got.roughness, shape.roughness, 0.001F) << where;
            ASSERT_NEAR(got.metal, shape.metal, 0.003F) << where;
            ASSERT_NEAR(got.glow, shape.glow, 0.003F) << where;
            ASSERT_EQ(got.occluder, shape.occluder) << where;
            if (hit.shape == stage.shapes_.data()) {
                ASSERT_EQ(got.normal, (vec3f{0.0F, 0.0F, 1.0F})) << "flat ground is exact";
            }
        }
        EXPECT_LT(edges, surfaces.size() / 7 / 100);
    }
}

// One pixel that is no number would become a black square when the picture is blurred.
TEST(GBuffer, ImpossibleLightIsNotPassedOn) {
    constexpr f32 LARGE = 64'000.0F;
    const f32 no = nan<f32>();
    const f32 all = inf<f32>();
    struct Case {
        vec3f emission;
        vec3f expected;
    };
    for (const auto& [emission, expected] : {
             Case{{no, 1.0F, no}, {0.0F, 1.0F, 0.0F}},
             Case{{all, -all, 1e30F}, {LARGE, 0.0F, LARGE}},
             Case{{-1.0F, 0.0F, 65'000.0F}, {0.0F, 0.0F, LARGE}},
         }) {
        Stage stage;
        stage.ground({.albedo = vec3f{0.0F}, .emission = emission});
        const auto photo = photograph(stage, {.day = {.sun_power = 0.0F, .sky_power = 0.0F}});
        EXPECT_LT(glm::distance(vec3f{photo.at({5, 5})}, expected), 0.01F * glm::length(expected)) << fmt::format("{}", photo.at({5, 5}));
        EXPECT_LT(glm::distance(photo.sourceAt({5, 5}), expected), 0.02F * glm::length(expected)) << fmt::format("{}", photo.sourceAt({5, 5}));
    }
    // A material of a game can say anything.
    for (const f32 much : {5.0F, -5.0F}) {
        const Shot shot{.day = {.sun_power = 1.0F, .sky_power = 0.5F}};
        Stage wrong;
        wrong.ground({.albedo = vec3f{0.5F}, .emission = vec3f{1.0F}, .glow = much, .roughness = 0.5F, .metal = much});
        Stage right;
        right.ground(
            {.albedo = vec3f{0.5F}, .emission = vec3f{1.0F}, .glow = much > 0.0F ? 1.0F : 0.0F, .roughness = 0.5F, .metal = much > 0.0F ? 1.0F : 0.0F});
        const auto is = photograph(wrong, shot);
        const auto should = photograph(right, shot);
        EXPECT_LT(glm::distance(is.at({5, 5}), should.at({5, 5})), 0.01F) << much;
        EXPECT_LT(glm::distance(is.sourceAt({5, 5}), should.sourceAt({5, 5})), 0.01F) << much;
    }
    Stage stage;
    stage.ground();
    const auto photo = photograph(stage, {.day = {.sun_power = 1e9F}});
    EXPECT_NEAR(photo.at({5, 5}).x, LARGE, 0.01F * LARGE);
}
