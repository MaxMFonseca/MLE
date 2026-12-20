#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include "FinishTest.h"

namespace {
constexpr Look DARK{.albedo = vec3f{0.0F}};
/// Glows with this color
Look glowing(vec3f color) {
    return {.albedo = vec3f{0.0F}, .emission = color};
}

/// One view with its memory
class Eye final {
  public:
    Seen see(const Stage& stage, const Shot& shot, f32 dt = 1.0F / 60.0F) {
        Pixels pixels;
        Seen ret;
        const auto point = runGraph(cache_, [&](Graph& g) {
            auto lit = drawLit(g, direct_, stage, shot);
            lit.view.last_view_proj = std::exchange(view_proj_, lit.view.view_proj);
            const auto image = finish_.steady(g, {.view = lit.view, .gbuffer = lit.gbuffer, .lit = lit.light.lit, .dt = dt});
            pixels = {g, image};
            ret.size = image.extent();
        });
        ret.pixels = pixels.read(point);
        return ret;
    }

  private:
    GraphCache cache_;
    DirectLight direct_;
    Finish finish_;
    mat4f view_proj_{1.0F};
};

Shot night(vec2u size = {320, 180}, u32 guard = 0) {
    return {.view = {.visible = size, .guard = guard}, .day = {.sun_power = 0.0F, .sky_power = 0.0F}};
}
/// The most that a color differs from another one, as a part of it
f32 off(vec4f is, vec4f should) {
    const vec3f change = glm::abs(vec3f{is} - vec3f{should});
    return std::max({change.r, change.g, change.b}) / (std::max({should.r, should.g, should.b}) + 0.02F);
}
}  // namespace

TEST(Steady, ThinThingsDontFlickerWhenTheCameraMoves) {
    Stage stage;
    stage.ground(DARK);
    // Half as wide as a pixel
    std::vector<vec3f> rods;
    for (u32 i = 0; i < 24; ++i) {
        rods.emplace_back((vec2f{vec2u{i % 6, i / 6}} * vec2f{3.1F, 2.3F}) - vec2f{8.0F, 3.5F}, 0.2F);
        stage.box(rods.back(), {0.8F, 0.025F, 0.05F}, glowing({4.0F, 2.0F, 1.0F}), glm::angleAxis(0.1F * as<f32>(i), vec3f{0, 0, 1}));
    }
    auto shot = night();
    const auto flicker = [&] {
        Eye eye;
        std::array<std::vector<f32>, 2> before;
        f64 sum = 0.0;
        for (u32 step = 0; step < 24; ++step) {
            shot.camera = gameCamera(vec3f{0.043F, 0.029F, 0.0F} * as<f32>(step));
            const auto seen = eye.see(stage, shot);
            std::vector<f32> now;
            std::ranges::transform(rods, std::back_inserter(now), [&](vec3f rod) {
                const vec2u pixel{shot.camera.project(rod, vec2f{shot.view.visible}).value_or(vec2f{8.0F})};
                f32 ret = 0.0F;
                for (u32 i = 0; i < 9; ++i) {
                    const f32 light = seen.at(pixel + vec2u{i % 3, i / 3} - 1U).r;
                    ret += light / (1.0F + light);  // About as an eye sees it
                }
                return ret;
            });
            for (usize i = 0; step > 5 && i < rods.size(); ++i) {
                sum += std::abs(before[1][i] - (0.5F * (now[i] + before[0][i])));
            }
            before[0] = std::exchange(before[1], std::move(now));
        }
        return sum;
    };
    const f64 with = flicker();
    const Setting off{"gfx.steady_edges", "false"};
    const f64 without = flicker();
    EXPECT_LT(with, 0.4 * without) << with << " and " << without;
}

TEST(Steady, StandingStillItIsTheSamePicture) {
    const Stage stage = Stage::random(3);
    auto shot = night({160, 90}, 7);
    shot.day = {};
    Eye eye;
    Seen seen;
    for (u32 i = 0; i < 3; ++i) {
        seen = eye.see(stage, shot);
    }
    const auto photo = photograph(stage, shot);
    for (u32 i = 0; i < photo.size.x * photo.size.y; ++i) {
        const vec2u pixel{i % photo.size.x, i / photo.size.x};
        ASSERT_LT(off(seen.at(pixel), photo.at(pixel)), 0.02F) << pixel.x << ", " << pixel.y;
        ASSERT_EQ(seen.at(pixel).a, photo.at(pixel).a);
    }
}

// Something goes away, a lamp goes on, and the camera jumps: the next picture knows it at once.
TEST(Steady, NothingOldStays) {
    Stage before;
    before.ground();
    before.box({0, 0, 1}, {2, 2, 1}, glowing({5, 0, 0}));
    Stage after;
    after.ground();
    after.box({6, 2, 1}, {1, 1, 1});
    auto shot = night();
    shot.day.sky_power = 0.2F;
    Eye eye;
    for (u32 i = 0; i < 4; ++i) {
        static_cast<void>(eye.see(before, shot));
    }
    const auto count = [&] {
        const auto seen = eye.see(after, shot);
        const auto photo = photograph(after, shot);
        u32 ret = 0;
        for (u32 i = 0; i < photo.size.x * photo.size.y; ++i) {
            const vec2u pixel{i % photo.size.x, i / photo.size.x};
            ret += off(seen.at(pixel), photo.at(pixel)) > 0.1F ? 1 : 0;
        }
        return ret;
    };
    // At edges a few pixels take a little longer.
    EXPECT_LT(count(), 100U);
    shot.lamps = {{.pos = {-3, 1, 2}, .power = 6.0F}};
    EXPECT_LT(count(), 100U);
    shot.camera = gameCamera({40, 10, 0});
    EXPECT_LT(count(), 100U);
}

TEST(Steady, AnySizeAndTimeIsFine) {
    const Stage stage = Stage::random(5);
    Eye eye;
    for (const auto& view : SIZES) {
        for (const f32 dt : {0.0F, 1.0F / 60.0F, 1000.0F}) {
            auto shot = night(view.visible, view.guard);
            shot.day = {};
            const auto seen = eye.see(stage, shot, dt);
            EXPECT_TRUE(std::ranges::all_of(seen.pixels, [](vec4f pixel) { return std::isfinite(pixel.r + pixel.g + pixel.b); }));
        }
    }
    static_cast<void>(eye.see(Stage{}, night()));  // Nothing at all
}
