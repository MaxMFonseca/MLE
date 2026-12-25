#include <algorithm>
#include <cmath>
#include <vector>

#include "FinishTest.h"
#include "mle/core/Console.h"
#include "shaders/iris.h"

// Smooth edges, and small pictures that get large

namespace {
/// Dark below a line that goes up to the right, and bright above it. In all 8 directions that it can have.
struct Slope {
    f32 slope = 0.0F;
    u32 way = 0;

    /// How much of a pixel is bright, when the picture has `size` pixels on each side and the pixels are 1 / `scale` as large
    [[nodiscard]] f32 bright(vec2u pixel, u32 size, u32 samples, f32 scale = 1.0F) const {
        u32 sum = 0;
        for (u32 i = 0; i < samples * samples; ++i) {
            const vec2f part = (vec2f{i % samples, i / samples} + 0.5F) / as<f32>(samples);  // NOLINT(bugprone-integer-division)
            vec2f p = (vec2f{pixel} + part) / scale;
            p.x = (way & 1U) != 0 ? as<f32>(size) - p.x : p.x;
            p.y = (way & 2U) != 0 ? as<f32>(size) - p.y : p.y;
            p = (way & 4U) != 0 ? vec2f{p.y, p.x} : p;
            sum += p.y < 11.3F + (slope * p.x) ? 1 : 0;
        }
        return as<f32>(sum) / as<f32>(samples * samples);
    }
};
constexpr u32 SIZE = 48;

/// A picture with this light. Grey numbers are linear.
ImageHnd fromGrey(vec2u size, const std::function<f32(vec2u)>& light) {
    return fromPicture(size, [&](vec2u p) { return vec4f{vec3f{Color{vec3f{light(p)}}.toSRGB()}, 1.0F}; });
}
/// Over all pixels but those next to the sides, where the end of a line cannot be known
f32 errorOf(const Seen& seen, const std::function<f32(vec2u)>& expected) {
    f32 sum = 0.0F;
    const u32 rim = seen.size.x / 6;
    for (u32 y = rim; y < seen.size.y - rim; ++y) {
        for (u32 x = rim; x < seen.size.x - rim; ++x) {
            sum += std::abs(seen.light({x, y}).x - expected({x, y}));
        }
    }
    return sum;
}
Seen antialiased(const ImageHnd& from) {
    Finish finish;
    return look(*from, [&](Graph& g, const GraphImage& picture) { return finish.antialias(g, picture); });
}
Seen upscaled(const ImageHnd& from, vec2u size) {
    Finish finish;
    return look(*from, [&](Graph& g, const GraphImage& picture) { return finish.upscale(g, picture, size); });
}
}  // namespace

TEST(Antialias, SlopedEdgesGetSmooth) {
    for (const f32 slope : {0.06F, 0.15F, 0.3F, 0.48F}) {
        for (u32 way = 0; way < 8; ++way) {
            const Slope edge{.slope = slope, .way = way};
            const auto steps = [&](vec2u p) { return edge.bright(p, SIZE, 1); };
            const auto smooth = [&](vec2u p) { return edge.bright(p, SIZE, 16); };
            const auto from = fromGrey({SIZE, SIZE}, steps);
            const f32 before = errorOf(look(*from, [](Graph&, const GraphImage& picture) { return picture; }), smooth);
            EXPECT_LT(errorOf(antialiased(from), smooth), 0.4F * before) << "slope " << slope << ", way " << way;
        }
    }
}

// Letters and straight walls have nothing to smooth.
TEST(Antialias, StraightEdgesStay) {
    const auto light = [](vec2u p) { return p.x > 9 && p.x < 30 && p.y > 12 && p.y < 40 ? 1.0F : 0.1F; };
    const auto seen = antialiased(fromGrey({SIZE, SIZE}, light));
    for (u32 i = 0; i < SIZE * SIZE; ++i) {
        const vec2u p{i % SIZE, i / SIZE};
        ASSERT_NEAR(seen.light(p).x, light(p), 0.12F) << "only corners get a little rounder" << fmt::format(" at {}", p);
    }
    for (const vec2u side : {vec2u{10, 26}, vec2u{9, 26}, vec2u{20, 13}, vec2u{20, 39}, vec2u{20, 40}, vec2u{29, 26}}) {
        EXPECT_NEAR(seen.light(side).x, light(side), 0.01F) << fmt::format("{}", side);
    }
}

TEST(Antialias, CanBeSwitchedOff) {
    auto* setting = Console::i().find("gfx.antialiasing");
    ASSERT_NE(setting, nullptr);
    ASSERT_EQ(setting->setFromString("false"), Result::OK);
    const auto from = fromGrey({SIZE, SIZE}, [](vec2u p) { return p.x > p.y ? 1.0F : 0.0F; });
    const auto seen = antialiased(from);
    setting->reset();
    EXPECT_TRUE(std::ranges::all_of(seen.pixels, [](vec4f pixel) { return pixel.r == 0.0F || pixel.r == 1.0F; }));
}

TEST(Upscale, EdgesAreSharperThanACameraWouldMakeThem) {
    for (const f32 scale : {2.0F, 1.0F / 0.77F}) {
        const u32 large = as<u32>(std::round(scale * as<f32>(SIZE)));
        const f32 exact = as<f32>(large) / as<f32>(SIZE);
        for (u32 way = 0; way < 8; ++way) {
            const Slope edge{.slope = 0.4F, .way = way};
            const auto from = fromGrey({SIZE, SIZE}, [&](vec2u p) { return edge.bright(p, SIZE, 16); });
            const auto seen = upscaled(from, {large, large});
            ASSERT_EQ(seen.size, vec2u(large));
            const auto small = look(*from, [](Graph&, const GraphImage& picture) { return picture; });
            Seen linear = seen;
            for (u32 i = 0; i < large * large; ++i) {
                const vec2f place = ((vec2f{i % large, i / large} + 0.5F) / exact) - 0.5F;  // NOLINT(bugprone-integer-division)
                const vec2f first = glm::floor(place);
                const vec2f part = place - first;
                const auto at = [&](f32 x, f32 y) { return small.light(vec2u{glm::clamp(first + vec2f{x, y}, 0.0F, as<f32>(SIZE - 1))}); };
                const vec3f light = glm::mix(glm::mix(at(0, 0), at(1, 0), part.x), glm::mix(at(0, 1), at(1, 1), part.x), part.y);
                linear.pixels[i] = Color{light}.toSRGB();
            }
            const auto wanted = [&](vec2u p) { return edge.bright(p, SIZE, 8, exact); };
            EXPECT_LT(errorOf(seen, wanted), 0.8F * errorOf(linear, wanted)) << "scale " << scale << ", way " << way;
        }
    }
}

TEST(Upscale, FlatColorsStay) {
    for (const vec3f color : {vec3f{0.0F}, vec3f{1.0F}, vec3f{0.8F, 0.4F, 0.1F}}) {
        const auto from = fromPicture({30, 20}, [&](vec2u) { return vec4f{color, 1.0F}; });
        for (const auto& pixel : upscaled(from, {60, 40}).pixels) {
            ASSERT_LT(glm::distance(pixel, vec4f{color, 1.0F}), 0.006F);
        }
    }
}

// A picture that lies over something else: its color is multiplied with alpha already, so a white one has the same number in all four channels.
TEST(Upscale, TransparentPicturesHaveNoRim) {
    const auto from = fromPicture({30, 30}, [](vec2u p) { return (2 * p.x) + p.y < 40 ? vec4f{0.0F} : vec4f{1.0F}; });
    const auto seen = upscaled(from, {60, 60});
    f32 worst = 0.0F;
    for (u32 i = 0; i < seen.pixels.size(); ++i) {
        const vec2u p{i % 60, i / 60};
        worst = std::max(worst, std::abs(seen.light(p).x - seen.at(p).a));
    }
    EXPECT_LT(worst, 0.02F);
}

// The smallest windows, and a step of a game in between
TEST(Finish, WorksInEverySize) {
    const auto iris = Pipelines::i().add<IrisPC>(
        GraphicsCI{.name = "Iris", .vert = "mle/shaders/fullscreen.vert", .frag = "shaders/iris.frag", .colors = {Finish::PICTURE}, .blend = Blend::ALPHA});
    for (const vec2u size : {vec2u{1, 1}, vec2u{1, 7}, vec2u{5, 1}, vec2u{2, 2}, vec2u{33, 17}}) {
        const auto from = fromLight(size, [](vec2u) { return vec4f{vec3f{0.5F}, 1.0F}; });
        for (const f32 radius : {100.0F, 0.0F}) {
            Finish finish;
            const auto seen = look(*from, [&](Graph& g, const GraphImage& lit) {
                auto picture = finish.develop(g, flatView(size), lit, {.bloom = 0.3F, .contrast = 1.1F, .vignette = 0.0F});
                g.graphics("Iris").color(picture, Keep{}).run([=](Pass& p) {
                    p.bind(iris, {.center = vec2f{size} * 0.5F, .radius = radius == 0.0F ? -10.0F : radius});
                    p.draw(3);
                });
                picture = finish.upscale(g, finish.antialias(g, picture), size * 2U);
                return finish.blur(g, picture, 3.0F);
            });
            ASSERT_EQ(seen.size, size * 2U);
            for (const auto& pixel : seen.pixels) {
                ASSERT_NEAR(pixel.r, radius == 0.0F ? 0.0F : 0.76F, 0.02F) << fmt::format("{} at radius {}", size, radius);
            }
        }
    }
}
