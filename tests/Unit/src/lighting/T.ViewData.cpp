#include "TestUtils.h"
#include "mle/lighting/GBuffer.h"
#include "mle/utils/RNG.h"

// Like worldPos() in mle/gbuffer.glsl. Light needs the place of each pixel, also where a map is large.
TEST(ViewData, PlacesComeBackFromTheirPixelAndDepth) {
    RNG rng{1};
    for (const f32 far_away : {0.0F, 500.0F, 5'000.0F}) {
        const vec3f target{far_away, -far_away, 10.0F};
        const auto view = viewData(Camera::lookAt(target + vec3f{3.0F, -7.0F, 22.0F}, target), {.visible = {1920, 1080}, .guard = 64});
        EXPECT_EQ(view.size, (vec2f{2048.0F, 1208.0F}));
        for (u32 i = 0; i < 1'000; ++i) {
            const vec3f place = target + vec3f{rng.rngf(-20.0F, 20.0F), rng.rngf(-12.0F, 12.0F), rng.rngf(0.0F, 10.0F)};
            const vec4f clip = view.view_proj * vec4f{place, 1.0F};
            const vec4f back = view.view_proj_inv * vec4f{vec3f{clip} / clip.w, 1.0F};
            // A float has steps of half a millimeter at 5,000.
            ASSERT_LT(glm::distance(vec3f{back} / back.w, place), 1e-4F + (far_away * 5e-7F)) << far_away;
            ASSERT_LT(glm::distance(vec3f{view.view_inv * (view.view * vec4f{place, 1.0F})}, place), 1e-4F + (far_away * 5e-7F)) << far_away;
        }
    }
}

// A window that is not there
TEST(ViewData, WorksWithoutPixels) {
    const auto view = viewData({}, {.visible = {0, 0}});
    for (i32 i = 0; i < 4; ++i) {
        EXPECT_FALSE(glm::any(glm::isnan(view.view_proj_inv[i])) || glm::any(glm::isinf(view.view_proj_inv[i])));
    }
}
