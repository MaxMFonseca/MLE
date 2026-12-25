#include <array>
#include <vector>

#include "TestUtils.h"
#include "mle/math/Easing.h"

namespace {
struct Curve {
    const char* name;
    f32 (*in)(f32);
    f32 (*out)(f32);
};
constexpr std::array CURVES{
    Curve{"Quad", ease::inQuad, ease::outQuad},
    Curve{"Cubic", ease::inCubic, ease::outCubic},
    Curve{"Back", ease::inBack, ease::outBack},
};
constexpr std::array ALL{ease::linear,   ease::inQuad,     ease::outQuad, ease::inOutQuad, ease::inCubic,
                         ease::outCubic, ease::inOutCubic, ease::inBack,  ease::outBack,   ease::outBounce};
}  // namespace

static_assert(ease::inOutCubic(0.25F) == 0.0625F, "for tables that the compiler makes");

TEST(Easing, StartsAtZeroAndEndsAtOne) {
    for (usize i = 0; i < ALL.size(); ++i) {
        const auto curve = ALL.at(i);
        EXPECT_EQ(curve(0.0F), 0.0F) << i;
        EXPECT_EQ(curve(1.0F), 1.0F) << i;
        EXPECT_EQ(curve(-3.0F), 0.0F) << i;
        EXPECT_EQ(curve(1e30F), 1.0F) << i;
        EXPECT_TRUE(std::isfinite(curve(nan<f32>()))) << i;
        // Without a jump, also where a curve is made of parts.
        for (int step = 0; step < 1'000; ++step) {
            const f32 t = as<f32>(step) * 0.001F;
            EXPECT_NEAR(curve(t), curve(t + 0.001F), 0.006F) << i << " at " << t;
        }
    }
}

TEST(Easing, InIsSlowAtTheStartAndOutAtTheEnd) {
    for (const auto& curve : CURVES) {
        EXPECT_LT(curve.in(0.1F), 0.02F) << curve.name;
        EXPECT_GT(curve.out(0.9F), 0.98F) << curve.name;
        for (int step = 0; step <= 100; ++step) {
            const f32 t = as<f32>(step) * 0.01F;
            EXPECT_NEAR(curve.in(t), 1.0F - curve.out(1.0F - t), 1e-6F) << curve.name;
        }
    }
    EXPECT_FLOAT_EQ(ease::inQuad(0.5F), 0.25F);
    EXPECT_FLOAT_EQ(ease::inCubic(0.5F), 0.125F);
    EXPECT_FLOAT_EQ(ease::inOutQuad(0.75F), 0.875F);
}

TEST(Easing, BackGoesATenthTooFar) {
    f32 lowest = 0.0F;
    f32 highest = 0.0F;
    for (int step = 0; step <= 1'000; ++step) {
        const f32 t = as<f32>(step) * 0.001F;
        lowest = std::min(lowest, ease::inBack(t));
        highest = std::max(highest, ease::outBack(t));
    }
    EXPECT_NEAR(lowest, -0.1F, 0.001F);
    EXPECT_NEAR(highest, 1.1F, 0.001F);
}

TEST(Easing, BounceLandsFourTimes) {
    // Each jump reaches a quarter of the height before.
    for (const f32 landing : {1.0F, 2.0F, 2.5F, 2.75F}) {
        EXPECT_NEAR(ease::outBounce(landing / 2.75F), 1.0F, 1e-5F);
    }
    for (const auto& [top, height] : {std::pair{1.5F, 0.25F}, {2.25F, 0.0625F}, {2.625F, 0.015625F}}) {
        EXPECT_NEAR(ease::outBounce(top / 2.75F), 1.0F - height, 1e-5F);
    }
}

TEST(Approach, ComesHalfwayInEveryHalfLife) {
    EXPECT_FLOAT_EQ(approach(0.0F, 8.0F, 0.5F, 0.5F), 4.0F);
    EXPECT_FLOAT_EQ(approach(0.0F, 8.0F, 1.5F, 0.5F), 7.0F);
    EXPECT_EQ(approach(vec2f{4.0F, 0.0F}, {0.0F, 8.0F}, 0.1F, 0.1F), (vec2f{2.0F, 4.0F}));
}

TEST(Approach, IsTheSameAtEveryFrameRate) {
    const auto after_a_second = [](std::initializer_list<int> steps_of_part) {
        f32 v = -10.0F;
        for (const int steps : steps_of_part) {
            const f32 dt = 1.0F / as<f32>(steps_of_part.size()) / as<f32>(steps);
            for (int i = 0; i < steps; ++i) {
                v = approach(v, 50.0F, dt, 0.3F);
            }
        }
        return v;
    };
    const f32 expected = 50.0F - (60.0F * std::exp2(-1.0F / 0.3F));
    EXPECT_NEAR(after_a_second({30}), expected, 1e-4F);
    EXPECT_NEAR(after_a_second({60}), expected, 1e-4F);
    EXPECT_NEAR(after_a_second({144}), expected, 1e-4F);
    EXPECT_NEAR(after_a_second({1, 57, 3}), expected, 1e-4F);
}

TEST(Approach, StaysOrArrivesAtTheEnds) {
    EXPECT_EQ(approach(3.0F, 8.0F, 0.0F, 0.5F), 3.0F);
    EXPECT_EQ(approach(3.0F, 8.0F, -1.0F, 0.5F), 3.0F);
    EXPECT_EQ(approach(3.0F, 8.0F, nan<f32>(), 0.5F), 3.0F);
    EXPECT_EQ(approach(3.0F, 8.0F, 0.1F, 0.0F), 8.0F);
    EXPECT_EQ(approach(3.0F, 8.0F, 0.1F, -1.0F), 8.0F);
    EXPECT_EQ(approach(3.0F, 8.0F, inf<f32>(), 0.5F), 8.0F);
    EXPECT_EQ(approach(8.1F, 8.1F, 0.1F, 0.5F), 8.1F) << "no shaking at the target";
}

// Whole numbers would lose what is less than 1 in every step.
template <typename T>
concept CanApproach = requires(T v) { approach(v, v, 0.1F, 0.5F); };
static_assert(CanApproach<f32> && CanApproach<vec3f> && !CanApproach<int>);
