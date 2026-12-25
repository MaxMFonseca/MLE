#include <algorithm>
#include <cmath>
#include <vector>

#include "FinishTest.h"
#include "mle/utils/RNG.h"

namespace {
constexpr vec3f GREY{0.2F};

/// Lines and flat colors over a grey picture. The mask has a guard band when it is larger.
Seen outline(vec2u size, vec2u mask_size, const std::vector<u8>& mask, const std::vector<Outline>& outlines, f32 width) {
    const auto picture = fromLight(size, [](vec2u) { return vec4f{GREY, 1.0F}; });
    const auto image = unwrap(Gpu::i().upload(ImageCI{.name = "Mask", .format = Fmt::R8, .extent = mask_size}, toBytes(mask)));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([](GpuFrame&) {});
    Finish finish;
    return look(*picture, [&](Graph& g, const GraphImage& lit) {
        const auto ret = finish.develop(g, flatView(size), lit, PLAIN);
        finish.outline(g, g.import(*image), outlines, width, ret);
        return ret;
    });
}

/// The same, pixel by pixel in all directions
vec3f referenceOutline(vec2i pixel, vec2i size, const std::vector<u8>& mask, const std::vector<Outline>& outlines, f32 width) {
    const auto at = [&](vec2i p) {
        const bool inside = p.x >= 0 && p.y >= 0 && p.x < size.x && p.y < size.y;
        return inside ? as<u32>(mask[as<usize>((p.y * size.x) + p.x)]) : 0U;
    };
    const u32 own = at(pixel) % 128;
    vec3f ret = GREY;
    if (at(pixel) > 128) {
        const auto& hidden = outlines[own - 1].hidden;
        ret = glm::mix(ret, vec3f{hidden.toLinear()}, hidden.a);
    }
    for (u32 number = as<u32>(outlines.size()); number > own; --number) {
        const auto& line = outlines[number - 1].line;
        f32 covered = 0.0F;
        for (i32 y = -20; y <= 20; ++y) {
            for (i32 x = -20; x <= 20; ++x) {
                const f32 distance = glm::length(vec2f{x, y});
                covered = at(pixel + vec2i{x, y}) % 128 == number ? std::max(covered, std::clamp(width + 1.0F - distance, 0.0F, 1.0F)) : covered;
            }
        }
        if (covered > 0.0F && line.a > 0.0F) {
            return glm::mix(ret, vec3f{line.toLinear()}, line.a * covered);
        }
    }
    return ret;
}
}  // namespace

// The higher number is too far away, but in the same row there is another one.
TEST(Outline, TheClosestOfTwoThingsCounts) {
    std::vector<u8> mask(usize{20} * 20);
    mask[(7 * 20) + 7] = 2;
    mask[(7 * 20) + 11] = 1;
    const auto seen = outline({20, 20}, {20, 20}, mask, {{.line = Color::RED}, {.line = Color::GREEN}}, 3.0F);
    const auto pixel = seen.at({10, 10});
    EXPECT_GT(pixel.r, 0.85F);
    EXPECT_LT(pixel.g, 0.3F);
}

TEST(Outline, EveryPixelIsRight) {
    const vec2u size{70, 50};
    RNG rng{3};
    const std::vector<Outline> outlines = {
        {.line = Color::RED, .hidden = Color{"#0000ff80"}},
        {.line = Color::ZERO, .hidden = Color::GREEN},  // Only seen behind something
        {.line = Color{"#ffff0080"}},
        {.line = Color::WHITE, .hidden = Color::BLUE},
    };
    for (const f32 width : {0.0F, 1.0F, 1.5F, 3.0F, 7.3F}) {
        std::vector<u8> mask(usize{size.x} * size.y);
        for (u32 i = 0; i < 9; ++i) {
            const vec2u from{rng.rngf(0.0F, 60.0F), rng.rngf(0.0F, 40.0F)};
            const vec2u to = glm::min(from + vec2u{rng.rngf(1.0F, 14.0F), rng.rngf(1.0F, 14.0F)}, size);
            const auto number = as<u8>(rng.rngf(1.0F, 4.999F) + (rng.rngf() < 0.4F ? 128.0F : 0.0F));
            for (u32 y = from.y; y < to.y; ++y) {
                std::fill_n(mask.begin() + as<std::ptrdiff_t>((y * size.x) + from.x), to.x - from.x, number);
            }
        }
        const auto seen = outline(size, size, mask, outlines, width);
        for (u32 i = 0; i < seen.pixels.size(); ++i) {
            const vec2i pixel{i % size.x, i / size.x};
            const vec3f expected = Color{referenceOutline(pixel, vec2i{size}, mask, outlines, width)}.toSRGB();
            // Mixed colors get rounded twice.
            ASSERT_LT(glm::distance(vec3f{seen.pixels[i]}, expected), 0.012F)
                << fmt::format("width {} at {}: {} and not {}", width, pixel, seen.pixels[i], expected);
        }
    }
}

// Numbers that nobody has described, wrong widths, and a mask with a guard band
TEST(Outline, SurvivesWhatAGameSays) {
    std::vector<u8> mask(usize{40} * 40, 0);
    mask[(20 * 40) + 20] = 1;
    mask[(5 * 40) + 5] = 77;
    mask[(6 * 40) + 5] = 255;
    const auto seen = outline({20, 20}, {40, 40}, mask, {{.line = Color::RED}}, 2.0F);
    EXPECT_GT(seen.at({11, 10}).r, 0.99F) << "the mask is 10 pixels larger on each side";
    EXPECT_LT(seen.at({14, 10}).r, 0.6F);
    for (const f32 width : {nan<f32>(), -5.0F, inf<f32>()}) {
        const auto other = outline({40, 40}, {40, 40}, mask, {{.line = Color::RED}}, width);
        EXPECT_EQ(other.at({20, 36}).r > 0.99F, width > 0.0F) << width << ": the widest line has 16 pixels";
        EXPECT_EQ(other.at({21, 20}).r > 0.99F, width > 0.0F) << width;
        EXPECT_LT(other.at({20, 38}).r, 0.6F) << width;
    }
    const auto none = outline({40, 40}, {40, 40}, mask, {}, 2.0F);
    EXPECT_LT(none.at({21, 20}).r, 0.6F);
}

// An enemy that is half behind a wall, with the shader that a game uses for the mask
TEST(Outline, AThingHalfBehindAWall) {
    Stage enemy;
    enemy.ball({0.0F, 0.0F, 1.0F}, vec3f{1.0F}, {.albedo = vec3f{0.3F}});
    Stage friendly;  // Behind the enemy, as seen from the camera
    friendly.ball({0.0F, 1.5F, 0.6F}, vec3f{0.8F}, {.albedo = vec3f{0.3F}});
    Stage world;
    world.ground({.albedo = vec3f{0.3F}});
    world.ball({0.0F, 0.0F, 1.0F}, vec3f{1.0F}, {.albedo = vec3f{0.3F}});
    world.ball({0.0F, 1.5F, 0.6F}, vec3f{0.8F}, {.albedo = vec3f{0.3F}});
    world.box({1.5F, -2.0F, 1.5F}, {1.5F, 0.2F, 1.5F}, {.albedo = vec3f{0.3F}});  // Its left side is at x = 0.
    const Shot shot{
        .camera = gameCamera({0.0F, 0.0F, 1.0F}, 0.9F, 8.0F), .view = {.visible = {160, 120}, .guard = 8}, .day = {.sun_power = 0.0F, .sky_power = 1.0F}};
    const auto pipeline = Pipelines::i().add<ShapesPC>(GraphicsCI{
        .name = "Shapes.Outline",
        .vert = "mle/shaders/fullscreen.vert",
        .frag = "shaders/shapes_outline.frag",
        .colors = {Fmt::R8},
        .depth = Fmt::D32F,
    });
    const std::vector<Outline> outlines = {{.line = Color::RED, .hidden = Color{"#ff000080"}}, {.line = Color::GREEN, .hidden = Color::GREEN}};
    for (const bool enemy_first : {false, true}) {
        DirectLight direct;
        Finish finish;
        const auto seen = look([&](Graph& g) {
            const auto lit = drawLit(g, direct, world, shot);
            const vec2u size = lit.gbuffer.depth.extent();
            const auto mask = g.image("Mask", {.format = Fmt::R8, .extent = size});
            const auto depth = g.image("MaskDepth", {.format = Fmt::D32F, .extent = size});
            g.graphics("Mask").sample(lit.gbuffer.depth).color(mask, Clear{}).depth(depth, Clear{}).run([=, &enemy, &friendly](Pass& p) {
                ViewData view = lit.view;
                view.gbuffer.depth = p.tex(lit.gbuffer.depth);
                (enemy_first ? enemy : friendly).draw(p, pipeline, view, enemy_first ? 1 : 2);
                (enemy_first ? friendly : enemy).draw(p, pipeline, view, enemy_first ? 2 : 1);
            });
            const auto picture = finish.develop(g, lit.view, lit.light.lit, PLAIN);
            finish.outline(g, mask, outlines, 3.0F, picture);
            return picture;
        });
        const auto at = [&](vec3f pos, vec2f offset = {}) { return seen.at(vec2u{shot.camera.project(pos, {160.0F, 120.0F}).value_or(vec2f{}) + offset}); };
        const auto is_red = [](vec4f c) { return c.r > 0.98F && c.g < 0.1F; };
        const vec3f center{0.0F, 0.0F, 1.0F};
        // As large as a ball is seen
        const f32 radius = 60.0F / std::tan(shot.camera.fov / 2.0F) / std::sqrt(63.0F);
        EXPECT_TRUE(is_red(at(center, {-radius - 1.5F, 0.0F}))) << "the line on the free side";
        EXPECT_TRUE(is_red(at(center, {radius + 1.5F, 0.0F}))) << "and on the wall";
        EXPECT_NEAR(at(center, {-0.5F * radius, 5.0F}).r, at(center, {-0.5F * radius, 5.0F}).g, 0.01F) << "the visible half has its own color";
        const auto hidden = at(center, {0.5F * radius, 5.0F});
        EXPECT_GT(hidden.r, hidden.g + 0.2F) << "a flat color over the wall";
        // The other ball looks out behind this one. What can be seen of the front one is not covered by it.
        const auto front = at(center, {-4.0F, -radius + 6.0F});
        EXPECT_NEAR(front.r, front.g, 0.01F) << (enemy_first ? "the enemy first" : "the enemy last");
    }
}
