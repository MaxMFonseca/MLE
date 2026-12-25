#include <cmath>

#include "TestUtils.h"
#include "mle/lighting/Fog.h"

// Glass and water of a game calculate with these numbers, so none of them may be without an end.
TEST(Fog, ShadersGetRealNumbers) {
    for (const f32 bad : {nan<f32>(), inf<f32>(), -inf<f32>()}) {
        const Fog fog{.color = Color{bad, 1.0F, bad},
                      .density = bad,
                      .height = bad,
                      .fade = bad,
                      .haze = bad,
                      .clear = bad,
                      .edge = {.center = {bad, 0.0F}, .size = {bad, bad}, .radius = bad, .width = bad}};
        const auto data = fog.data();
        for (const f32 number : {data.color.r, data.color.b, data.density, data.height, data.fade, data.haze, data.clear, data.edge_center.x, data.edge_size.x,
                                 data.edge_radius, data.edge_width}) {
            EXPECT_TRUE(std::isfinite(number)) << bad;
        }
        EXPECT_EQ(data.color.g, 1.0F);
        EXPECT_EQ(data.edge_width, 0.0F);
        EXPECT_GT(data.fade, 0.0F);
    }
}
