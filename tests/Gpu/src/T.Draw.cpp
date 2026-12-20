#include <algorithm>
#include <array>
#include <vector>

#include "GpuTest.h"

namespace {
constexpr vec4f WHITE{1};

GraphicsCI plain(const std::string& name) {
    return {.name = name, .vert = "shaders/corners.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA16F}};
}

/// Draws these corners. Their buffer is the memory of the frame.
void drawCorners(Commands& cmd, const GraphicsCI& ci, const std::vector<Corner>& corners) {
    const auto pipeline = Pipelines::i().add<CornersPC>(ci);
    ASSERT_EQ(pipeline.waitReady(), Result::OK);
    const auto memory = Gpu::i().frame().alloc<Corner>(corners.size());
    std::ranges::copy(corners, memory.cpu);
    cmd.bind(pipeline, {.corners = memory.gpu});
    cmd.draw(as<u32>(corners.size()));
}

std::vector<Corner> operator+(std::vector<Corner> a, const std::vector<Corner>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

/// Which pixels are not black, as a picture
std::string drawn(const Canvas& canvas, vec2u size) {
    std::string ret;
    const auto pixels = canvas.pixels();
    for (u32 y = 0; y < size.y; ++y) {
        for (u32 x = 0; x < size.x; ++x) {
            ret += pixels.at((y * size.x) + x).x > 0 ? '#' : '.';
        }
        ret += '\n';
    }
    return ret;
}
}  // namespace

TEST(Draw, ATriangleHasTheRightPixels) {
    constexpr u32 SIZE = 32;
    const std::vector<Corner> corners = {
        {.pos = {-0.9F, -0.7F}, .depth = 0.5F, .color = {1, 0, 0, 1}},
        {.pos = {-0.3F, 0.8F}, .depth = 0.5F, .color = {0, 1, 0, 1}},
        {.pos = {0.9F, 0.1F}, .depth = 0.5F, .color = {0, 0, 1, 1}},
    };
    const Canvas canvas{{SIZE, SIZE}};
    const vec4f background{0.25F, 0.5F, 0.75F, 0};
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, plain("Triangle"), corners); }, background);

    // The same on the CPU, for the middle of each pixel
    const auto area = [](vec2f a, vec2f b, vec2f c) { return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x)); };
    const auto pixels = canvas.pixels();
    u32 inside = 0;
    for (u32 i = 0; i < pixels.size(); ++i) {
        const vec2f at = ((vec2f(i % SIZE, i / SIZE) + 0.5F) / as<f32>(SIZE) * 2.0F) - 1.0F;
        const f32 all = area(corners[0].pos, corners[1].pos, corners[2].pos);
        const vec3f share =
            vec3f{area(corners[1].pos, corners[2].pos, at), area(corners[2].pos, corners[0].pos, at), area(corners[0].pos, corners[1].pos, at)} / all;
        const bool is_inside = std::min({share.x, share.y, share.z}) > 0;
        const auto expected = is_inside ? vec4f{share, 1} : background;
        EXPECT_LT(glm::length(pixels[i] - expected), 0.01F) << i % SIZE << ", " << i / SIZE;
        inside += is_inside ? 1 : 0;
    }
    EXPECT_GT(inside, 200U);
}

TEST(Draw, EveryBlendModeGivesTheRightColor) {
    constexpr vec4f OLD{0.25F, 0.5F, 0.75F, 0.25F};
    constexpr vec4f NEW{0.5F, 0.25F, 1, 0.5F};
    const std::vector<std::pair<Blend, vec4f>> expected = {
        {Blend::NONE, NEW},
        {Blend::ALPHA, {0.375F, 0.375F, 0.875F, 0.625F}},
        {Blend::PREMULTIPLIED, {0.625F, 0.5F, 1.375F, 0.625F}},
        {Blend::SUM, {0.75F, 0.75F, 1.75F, 0.75F}},
        {Blend::ADDITIVE, {0.75F, 0.75F, 1.75F, 0.25F}},
        {Blend::MULTIPLY, {0.125F, 0.125F, 0.75F, 0.25F}},
        {Blend::ALPHA_ON_COLOR, {0.375F, 0.375F, 0.875F, 0.25F}},
    };
    const Canvas canvas{{2, 2}};
    for (const auto& [blend, color] : expected) {
        auto ci = plain("Blend");
        ci.blend = blend;
        canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, quad({-1, -1}, {1, 1}, NEW)); }, OLD);
        EXPECT_EQ(canvas.pixel({1, 1}), color) << enumName(blend) << fmt::format(" {}", canvas.pixel({1, 1}));
    }
}

TEST(Draw, EachColorGoesIntoItsImage) {
    const Canvas canvas{{2, 2}, 3};
    canvas.draw([&](Commands& cmd) {
        const GraphicsCI ci{.name = "Three colors",
                            .vert = "shaders/corners.vert",
                            .frag = "shaders/three_colors.frag",
                            .colors = {Fmt::RGBA16F, Fmt::RGBA16F, Fmt::RGBA16F},
                            .blend = Blend::ADDITIVE};
        drawCorners(cmd, ci, quad({-1, -1}, {1, 1}, {0.25F, 0.5F, 1, 1}) + quad({-1, -1}, {1, 1}, {0.25F, 0.5F, 1, 1}));
    });
    EXPECT_EQ(canvas.pixel({0, 0}, 0), vec4f(0.5F, 1, 2, 0));
    EXPECT_EQ(canvas.pixel({0, 0}, 1), vec4f(1.5F, 1, 0, 0));
    EXPECT_EQ(canvas.pixel({0, 0}, 2), vec4f(2, 4, 8, 0));
}

// 1 is near and 0 is far.
TEST(Draw, WhatIsNearHidesWhatIsFar) {
    constexpr vec4f RED{1, 0, 0, 1};
    constexpr vec4f GREEN{0, 1, 0, 1};
    const Canvas canvas{{1, 1}, 1, true};
    auto ci = plain("Depth");
    ci.depth = Fmt::D32F;
    const auto draw = [&](const std::vector<Corner>& corners, f32 clear_depth = 0.0F) {
        canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, corners); }, {}, clear_depth);
        return canvas.pixel({0, 0});
    };
    const auto at = [](f32 depth, const vec4f& color) { return quad({-1, -1}, {1, 1}, color, depth); };

    EXPECT_EQ(draw(at(0.6F, RED) + at(0.4F, GREEN)), RED);
    EXPECT_EQ(draw(at(0.4F, RED) + at(0.6F, GREEN)), GREEN);
    EXPECT_EQ(draw(at(0.4F, RED) + at(0.4F, GREEN)), GREEN) << "At the same place, the last one";
    EXPECT_FLOAT_EQ(canvas.depths().front(), 0.4F);

    ci.depth_write = false;
    EXPECT_EQ(draw(at(0.6F, RED) + at(0.4F, GREEN), 0.5F), RED);
    EXPECT_EQ(draw(at(0.6F, RED) + at(0.55F, GREEN), 0.5F), GREEN);
    EXPECT_EQ(canvas.depths().front(), 0.5F);

    ci.depth_test = false;
    EXPECT_EQ(draw(at(0.4F, RED), 0.5F), RED);
    EXPECT_EQ(canvas.depths().front(), 0.5F);

    ci.depth_write = true;
    EXPECT_EQ(draw(at(0.6F, RED) + at(0.4F, GREEN), 0.5F), GREEN);
    EXPECT_FLOAT_EQ(canvas.depths().front(), 0.4F);

    ci.depth_test = true;
    EXPECT_EQ(draw(at(1.5F, RED)), vec4f{0});
    ci.depth_clamp = true;
    EXPECT_EQ(draw(at(1.5F, RED)), RED);
    EXPECT_EQ(canvas.depths().front(), 1.0F);

    ci.depth_bias = -1000;
    EXPECT_EQ(draw(at(0.5F, RED), 0.5F), vec4f{0}) << "Negative values move away";
    ci.depth_bias = 1000;
    EXPECT_EQ(draw(at(0.5F, RED), 0.5F), RED);
    ci.depth_bias = 0;
    ci.depth_bias_slope = -1;
    auto slope = at(0.5F, RED);
    for (auto& corner : slope) {
        corner.depth += corner.pos.x * 0.25F;
    }
    EXPECT_NE(draw(slope), vec4f{0});
    EXPECT_FLOAT_EQ(canvas.depths().front(), 0.5F - 0.5F) << "The slope is 0.5 for each pixel";
}

// Soft particles and decals want that. Both are fine with the layout UPLOADED.
TEST(Draw, DepthIsTestedAndReadAtTheSameTime) {
    const Canvas canvas{{2, 1}, 1, true};
    auto ci = plain("Depth");
    ci.depth = Fmt::D32F;
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, quad({-1, -1}, {0, 1}, WHITE, 0.25F) + quad({0, -1}, {1, 1}, WHITE, 0.75F)); });
    ci.name = "Read depth";
    ci.frag = "shaders/image.frag";
    ci.depth_write = false;
    auto corners = quad({-1, -1}, {1, 1}, vec4f(0, 0, canvas.depthTex(), NEAREST_CLAMP), 0.5F);
    for (auto& corner : corners) {
        corner.color.x = (corner.pos.x + 1) / 2;
    }
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, corners); }, vec4f{9}, std::nullopt);
    EXPECT_EQ(canvas.pixels(), (std::vector<vec4f>{{0.25F, 0, 0, 1}, vec4f{9}}));
}

TEST(Draw, OnlyDepthNeedsNoFragmentShader) {
    const Canvas canvas{{1, 1}, 0, true};
    canvas.draw([&](Commands& cmd) {
        drawCorners(cmd, {.name = "Only depth", .vert = "shaders/corners.vert", .depth = Fmt::D32F}, quad({-1, -1}, {1, 1}, WHITE, 0.25F));
    });
    EXPECT_EQ(canvas.depths().front(), 0.25F);
}

TEST(Draw, TheFrontGoesAgainstTheClock) {
    auto front = quad({-1, -1}, {0, 1}, WHITE);
    auto back = quad({0, -1}, {1, 1}, WHITE);
    std::ranges::reverse(back);
    const Canvas canvas{{4, 1}};
    for (const auto& [cull, picture] : {std::pair{Cull::NONE, "####\n"}, std::pair{Cull::BACK, "##..\n"}, std::pair{Cull::FRONT, "..##\n"}}) {
        auto ci = plain("Cull");
        ci.cull = cull;
        canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, front + back); });
        EXPECT_EQ(drawn(canvas, {4, 1}), picture) << enumName(cull);
    }
}

TEST(Draw, StripsLinesAndWireframes) {
    const auto corner = [](f32 x, f32 y) { return Corner{.pos = {x, y}, .depth = 0.5F, .color = WHITE}; };
    const Canvas canvas{{8, 4}};
    auto ci = plain("Strip");
    ci.topology = Topology::TRIANGLE_STRIP;
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, {corner(-1, -1), corner(-1, 1), corner(0.5F, -1), corner(0.5F, 1)}); });
    EXPECT_EQ(drawn(canvas, {8, 4}), "######..\n######..\n######..\n######..\n");

    ci.topology = Topology::LINES;
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, {corner(-1, -0.25F), corner(1, -0.25F), corner(-0.625F, 0.75F), corner(0.375F, 0.75F)}); });
    EXPECT_EQ(drawn(canvas, {8, 4}), "........\n########\n........\n.####...\n");

    ci.topology = Topology::TRIANGLES;
    ci.wireframe = true;
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, quad({-0.875F, -0.75F}, {0.875F, 0.75F}, WHITE)); });
    const auto picture = drawn(canvas, {8, 4});
    EXPECT_TRUE(picture.starts_with("#######")) << picture;
    EXPECT_TRUE(picture.contains('.')) << picture;
}

// Each quad of one draw reads another image, and pixels that lie next to each other do too.
TEST(Draw, EveryPixelCanHaveAnotherImage) {
    constexpr u32 COUNT = 64;
    std::vector<ImageHnd> images;
    std::vector<Corner> corners;
    for (u32 i = 0; i < COUNT; ++i) {
        images.push_back(halfImage({.name = "Pixel", .extent = {1, 1}}, [i](u32, u32, u32, u32) { return vec4f(i, 2 * i, 0, 1); }));
        const vec2f from = (vec2f(i % 8, i / 8) / 4.0F) - 1.0F;
        corners = corners + quad(from, from + 0.25F, vec4f(0.5F, 0.5F, images[i]->tex(), i % 2 == 0 ? LINEAR_CLAMP : NEAREST_REPEAT));
    }
    auto ci = plain("Images");
    ci.frag = "shaders/image.frag";
    const Canvas canvas{{8, 8}};
    canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, corners); });
    const auto pixels = canvas.pixels();
    for (u32 i = 0; i < COUNT; ++i) {
        EXPECT_EQ(pixels.at(i), vec4f(i, 2 * i, 0, 1)) << i;
    }
}

// One pixel of the screen covers 8 pixels of the image from left to right, and one from top to bottom.
TEST(Draw, GroundThatIsSeenFromTheSideStaysSharp) {
    const auto image = halfImage({.name = "Mips", .extent = {64, 64}, .mips = 4}, [](u32, u32, u32 mip, u32) { return vec4f{as<f32>(mip)}; });
    auto ci = plain("Images");
    ci.frag = "shaders/image.frag";
    const Canvas canvas{{8, 8}};
    for (const auto& [smp, mip] : {std::pair{LINEAR_REPEAT, 3.0F}, std::pair{ANISO_REPEAT, 0.0F}}) {
        auto corners = quad({-1, -1}, {1, 1}, vec4f(0, 0, image->tex(), smp));
        for (auto& corner : corners) {
            corner.color.x = (corner.pos.x + 1) / 2;
            corner.color.y = (corner.pos.y + 1) / 16;
        }
        canvas.draw([&](Commands& cmd) { drawCorners(cmd, ci, corners); });
        EXPECT_NEAR(canvas.pixel({3, 3}).x, mip, 0.1F) << smp;
    }
}
