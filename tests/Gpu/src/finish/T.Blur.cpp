#include <algorithm>
#include <cmath>
#include <vector>

#include "FinishTest.h"

namespace {
/// A white bar over the whole height, blurred. Returns the middle row.
std::vector<f32> bar(f32 radius) {
    const auto from = fromPicture({300, 60}, [](vec2u p) { return vec4f{vec3f{p.x >= 140 && p.x < 160 ? 1.0F : 0.0F}, 1.0F}; });
    Finish finish;
    const auto seen = look(*from, [&](Graph& g, const GraphImage& picture) { return finish.blur(g, picture, radius); });
    std::vector<f32> ret;
    ret.reserve(seen.size.x);
    for (u32 x = 0; x < seen.size.x; ++x) {
        ret.push_back(seen.light({x, 30}).x);
    }
    return ret;
}
f32 sumOf(const std::vector<f32>& row) {
    return std::ranges::fold_left(row, 0.0F, std::plus{});
}
/// Standard deviation around the middle
f32 widthOf(const std::vector<f32>& row) {
    f32 sum = 0.0F;
    for (usize x = 0; x < row.size(); ++x) {
        sum += row[x] * std::pow(as<f32>(x) + 0.5F - 150.0F, 2.0F);
    }
    return std::sqrt(sum / sumOf(row));
}
}  // namespace

TEST(Blur, ItIsAsWideAsItSays) {
    const f32 before = widthOf(bar(0.0F));
    for (const f32 radius : {1.0F, 2.5F, 6.0F, 10.0F, 24.0F}) {
        const auto row = bar(radius);
        // Variances add up.
        EXPECT_NEAR(std::sqrt(std::pow(widthOf(row), 2.0F) - (before * before)), radius, 0.12F * radius) << radius;
        EXPECT_NEAR(sumOf(row), 20.0F, 0.4F) << radius;
    }
}

// So a menu can blur the picture slowly while it opens.
TEST(Blur, ItGrowsWithoutJumps) {
    auto before = bar(0.0F);
    for (u32 step = 1; step <= 27; ++step) {
        const f32 radius = step < 8 ? 0.25F * as<f32>(step) : 0.5F * as<f32>(step - 4);
        const auto now = bar(radius);
        f32 worst = 0.0F;
        for (usize x = 0; x < now.size(); ++x) {
            worst = std::max(worst, std::abs(now[x] - before[x]));
        }
        EXPECT_LT(worst, 0.13F) << radius;
        before = now;
    }
}
