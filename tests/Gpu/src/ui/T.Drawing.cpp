#include <stb_truetype.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "../assets/AssetsTest.h"
#include "../lighting/Stage.h"
#include "mle/core/Allocations.h"
#include "mle/render/FramePacket.h"
#include "mle/scene/Scene.h"
#include "mle/ui/Drawing.h"
#include "mle/ui/TestUI.h"
#include "mle/utils/Color.h"
#include "mle/utils/RNG.h"

namespace {
bool isIn(vec2f p, const vec4f& box, f32 radius = 0.0F) {
    const vec2f half = (vec2f{box.z, box.w} - vec2f{box}) * 0.5F;
    const f32 r = std::min({radius, half.x, half.y});
    const vec2f q = glm::max(glm::abs(p - vec2f{box} - half) - half + r, vec2f{0.0F});
    return r > 0.0F ? glm::length(q) < r : p.x > box.x && p.y > box.y && p.x < box.z && p.y < box.w;
}
f32 distanceTo(vec2f p, const vec4f& box, f32 radius) {
    const vec2f half = (vec2f{box.z, box.w} - vec2f{box}) * 0.5F;
    const f32 r = std::min({radius, half.x, half.y});
    return glm::length(glm::max(glm::abs(p - vec2f{box} - half) - half + r, vec2f{0.0F})) - r;
}
vec4f light(vec4f srgb) {
    return {vec3f{Color{vec4f{vec3f{srgb}, 1.0F}}.toLinear()} * srgb.a, srgb.a};
}
vec4f numbers(u32 color) {
    return glm::unpackUnorm4x8(color);
}

/// A quad at one point, with hard edges
vec4f reference(const UiQuad& quad, const std::vector<UiClip>& clips, vec2f p) {
    if (quad.clip != 0 && (!isIn(p, clips[quad.clip].shape, clips[quad.clip].radius) || !isIn(p, clips[quad.clip].seen))) {
        return vec4f{0.0F};
    }
    if (quad.kind == UI_SHADOW) {
        const f32 near = std::clamp(1.0F - (distanceTo(p, quad.shape, quad.radius) / quad.soft), 0.0F, 1.0F);
        return isIn(p, quad.shape, quad.radius) ? vec4f{0.0F} : light(numbers(quad.colors.x)) * near * near * quad.opacity;
    }
    if (!isIn(p, quad.shape, quad.radius)) {
        return vec4f{0.0F};
    }
    const vec2f size = vec2f{quad.shape.z, quad.shape.w} - vec2f{quad.shape};
    const vec2f part = (p - vec2f{quad.shape}) / size;
    const vec2f middle = (part - 0.5F) * size;
    const f32 turn = std::fmod((std::atan2(middle.x, -middle.y) / (2.0F * std::numbers::pi_v<f32>)) + 1.0F, 1.0F);
    const bool filled = std::array{part.x, 1.0F - part.x, part.y, 1.0F - part.y, turn}.at(quad.filled_from) < quad.filled;
    const vec4f color =
        glm::mix(glm::mix(numbers(quad.colors.x), numbers(quad.colors.y), part.x), glm::mix(numbers(quad.colors.z), numbers(quad.colors.w), part.x), part.y);
    vec4f ret = filled ? light(color) : vec4f{0.0F};
    const vec4f inner = quad.shape + vec4f{quad.border, quad.border, -quad.border, -quad.border};
    const f32 radius = std::min({quad.radius, size.x * 0.5F, size.y * 0.5F});
    if (quad.border > 0.0F && (inner.x >= inner.z || inner.y >= inner.w || !isIn(p, inner, std::max(0.0F, radius - quad.border)))) {
        const vec4f line = light(numbers(quad.border_color));
        ret = ret * (1.0F - line.a) + line;
    }
    return ret * quad.opacity;
}

class DrawingTest : public AssetsTest {
  protected:
    static constexpr vec4f BACKGROUND{0.2F, 0.05F, 0.4F, 1.0F};

    /// What a frame of the UI looks like, over a color. The numbers are those in the picture: sRGB.
    std::vector<vec4f> draw(const ui::Frame& frame, const vec4f& background = {}, const Moving<Camera>* camera = nullptr, f32 alpha = 1.0F) {
        Pixels pixels;
        const auto point = runFrame([&](GpuFrame& gpu_frame) {
            Assets::i().beginDrawing();
            Graph g{gpu_frame, cache_};
            const auto target = g.image("Target", {.format = Fmt::RGBA8_SRGB, .extent = vec2u{frame.size}});
            g.graphics("Background").color(target, Clear{background});
            pass_.draw(g, frame, target, camera, alpha);
            pixels = {g, target};
            g.execute();
        });
        return pixels.read(point);
    }
    /// The frame of the UI, when everything that it needs is there
    const ui::Frame& frame() {
        onMain([&] { draw(); });
        return *packet_.find<ui::Frame>();
    }
    void draw() {
        packet_.begin(packet_.number + 1);
        UI::i().draw(packet_);
    }
    static void waitForLetters() {
        UI::i().drawing_->jobs_.wait();
        settle();
    }

    ui::UiPass pass_{Fmt::RGBA8_SRGB};
    FramePacket packet_;
    GraphCache cache_;
};
}  // namespace

// Against hard edges with 8 x 8 points in each pixel: boxes with corners that are larger than they are, borders, shadows, clocks, areas in areas
TEST_F(DrawingTest, QuadsAreAsTheyShouldBe) {
    waitForPipelines();
    constexpr vec2u SIZE{96, 72};
    RNG rng{11};
    const auto color = [&] { return glm::packUnorm4x8(vec4f{rng.rngf(), rng.rngf(), rng.rngf(), rng.rngf() < 0.5F ? 1.0F : rng.rngf()}); };
    const auto box = [&](f32 most) {
        const vec2f begin = glm::floor(vec2f{rng.rngf(-10.0F, 90.0F), rng.rngf(-10.0F, 66.0F)});
        return vec4f{begin, begin + glm::floor(vec2f{rng.rngf(1.0F, most), rng.rngf(1.0F, most)})};
    };
    f64 all = 0.0;
    f32 most = 0.0F;
    u32 wrong = 0;
    constexpr u32 ROUNDS = 8;
    for (u32 round = 0; round < ROUNDS; ++round) {
        ui::Frame frame{.size = vec2f{SIZE}, .clips = {{}}};
        for (int i = 0; i < 3; ++i) {
            const vec4f shape = box(90.0F);
            frame.clips.push_back({.shape = shape, .seen = i == 0 ? box(90.0F) : shape, .radius = rng.rngf(0.0F, 30.0F)});
        }
        for (int i = 0; i < 12; ++i) {
            const vec4f shape = box(50.0F);
            const bool plain = rng.rngf() < 0.5F;
            const bool shadow = rng.rngf() < 0.25F;
            const u32 one = color();
            frame.quads.push_back({
                .rect = shape,
                .shape = shape,
                .uv = {},
                .colors = plain ? vec4u{one} : vec4u{color(), color(), color(), color()},
                .border_color = color(),
                .border = rng.rngf() < 0.5F ? 0.0F : std::floor(rng.rngf(1.0F, 9.0F)),
                .radius = rng.rngf() < 0.4F ? 0.0F : rng.rngf(2.0F, 40.0F),
                .soft = shadow ? rng.rngf(2.0F, 20.0F) : 0.0F,
                .filled = rng.rngf() < 0.5F ? 1.0F : rng.rngf(-0.1F, 1.1F),
                .opacity = rng.rngf() < 0.5F ? 1.0F : rng.rngf(),
                .filled_from = as<u32>(rng.rngf(0.0F, 4.99F)),
                .kind = shadow ? UI_SHADOW : UI_BOX,
                .clip = rng.rngf() < 0.6F ? 0U : as<u32>(rng.rngf(1.0F, 3.99F)),
                .picture = 0,
                .place = 0,
            });
        }
        const auto is = draw(frame, BACKGROUND);
        std::vector<vec4f> should(is.size(), BACKGROUND);
        Jobs::i().parallelFor("Reference", is.size(), SIZE.x, [&](usize begin, usize end) {
            for (usize i = begin; i < end; ++i) {
                const vec2f at(i % SIZE.x, i / SIZE.x);
                for (const auto& quad : frame.quads) {
                    if (!isIn(at + 0.5F, quad.rect + (vec4f{-1.0F, -1.0F, 1.0F, 1.0F} * (quad.soft + 1.0F)))) {
                        continue;
                    }
                    vec4f sum{0.0F};
                    for (u32 k = 0; k < 64; ++k) {
                        sum += reference(quad, frame.clips, at + (vec2f(k % 8, k / 8) + 0.5F) / 8.0F);
                    }
                    should[i] = should[i] * (1.0F - (sum.a / 64.0F)) + (sum / 64.0F);
                }
            }
        });
        for (usize i = 0; i < is.size(); ++i) {
            const f32 off = glm::distance(vec3f{light(vec4f{vec3f{is[i]}, 1.0F})}, vec3f{should[i]});
            all += off;
            most = std::max(most, off);
            wrong += off > 0.02F ? 1 : 0;
        }
    }
    const f64 pixels = f64{SIZE.x} * SIZE.y * ROUNDS;
    fmt::print("quads: {:.5f} off in the middle, {:.3f} at most, {:.2f} % by more than 0.02\n", all / pixels, most, 100.0 * wrong / pixels);
    EXPECT_LT(all / pixels, 0.004);  // The target has 8 bits, and rounds after each quad.
    EXPECT_LT(most, 0.15F);
    EXPECT_LT(wrong / pixels, 0.004);
}

// Against points that lie close to each other on the exact curve. Half see-through ones are nowhere darker, because they are one piece.
TEST_F(DrawingTest, LinesAreAsWideAsTheyShouldBe) {
    waitForPipelines();
    constexpr vec2u SIZE{160, 120};
    files_.write("test/page.lua",
                 R"(return ui.component(function() return { at = "fill", { line = live.line, thickness = live.thickness, color = "#ffffff80" } } end))");
    tell();
    std::optional<TestUI> test;
    f32 pixels = 0.0F;
    onMain([&] {
        test.emplace(vec2i{SIZE});
        pixels = UI::i().pixels();
    });
    RNG rng{5};
    for (int round = 0; round < 12; ++round) {
        const bool is_curve = round % 3 != 0;
        std::vector<f32> line(is_curve ? 8 : 4);
        std::ranges::generate(line, [&] { return rng.rngf(10.0F, 110.0F) / pixels; });
        const f32 thickness = rng.rngf(1.0F, 12.0F);
        onMain([&] {
            UI::i().set("line", line);
            UI::i().set("thickness", thickness / pixels);
            if (round == 0) {
                test->open("test/page");
            }
            test->wait(0.02F);
        });
        const auto is = draw(frame());
        const auto point = [&](usize i) { return vec2f{line[i * 2], line[(i * 2) + 1]} * pixels; };
        std::vector<vec2f> on_it;
        for (int i = 0; i <= 2000; ++i) {
            const f32 s = as<f32>(i) / 2000.0F;
            const f32 l = 1.0F - s;
            on_it.push_back(is_curve ? (point(0) * l * l * l) + (point(1) * 3.0F * l * l * s) + (point(2) * 3.0F * l * s * s) + (point(3) * s * s * s)
                                     : glm::mix(point(0), point(1), s));
        }
        f32 most = 0.0F;
        for (usize i = 0; i < is.size(); ++i) {
            const vec2f at = vec2f(i % SIZE.x, i / SIZE.x) + 0.5F;
            f32 near = 1e9F;
            for (const vec2f& one : on_it) {
                near = std::min(near, glm::distance(one, at));
            }
            const f32 should = std::clamp((thickness * 0.5F) - near + 0.5F, 0.0F, 1.0F) * (128.0F / 255.0F);
            most = std::max(most, std::abs(is[i].a - should));
        }
        EXPECT_LT(most, 0.08F) << round;
    }
    onMain([&] { test.reset(); });
}

// A bar is where its monster is, also between two pixels, and it has the same light there as at a whole one.
TEST_F(DrawingTest, ThingsInTheWorldMoveBetweenSteps) {
    waitForPipelines();
    constexpr vec2u SIZE{160, 120};
    Moving<Camera> camera = Camera::lookAt({0, 0, 10}, {0, 0, 0});
    ui::Frame frame{.size = vec2f{SIZE}, .clips = {{}}};
    frame.places.push_back({.at = vec3f{-2, 0, 0}, .from = {10, 5}});
    frame.places[0].at.move({2, 0.5F, 0});
    frame.places.push_back({.at = vec3f{0, 0, 20}});
    UiQuad quad{};
    quad.rect = quad.shape = {0, 0, 20, 10};
    quad.colors = vec4u{0xFFFFFFFFU};
    quad.filled = quad.opacity = 1.0F;
    quad.place = 1;
    frame.quads.push_back(quad);
    quad.place = 2;  // Behind the camera
    frame.quads.push_back(quad);
    for (const f32 alpha : {0.0F, 0.21F, 0.5F, 0.83F, 1.0F}) {
        const auto pixels = draw(frame, {}, &camera, alpha);
        const vec2f should = camera.now.project(glm::mix(vec3f{-2, 0, 0}, vec3f{2, 0.5F, 0}, alpha), vec2f{SIZE}).value();
        f32 sum = 0.0F;
        vec2f middle{0.0F};
        for (usize i = 0; i < pixels.size(); ++i) {
            sum += pixels[i].a;
            middle += (vec2f(i % SIZE.x, i / SIZE.x) + 0.5F) * pixels[i].a;
        }
        EXPECT_NEAR(sum, 200.0F, 1.0F) << alpha;
        EXPECT_LT(glm::distance(middle / sum, should), 0.02F) << alpha;
    }
    const auto without = draw(frame);
    EXPECT_TRUE(std::ranges::all_of(without, [](const vec4f& pixel) { return pixel.a == 0.0F; })) << "Nobody knows where the world is.";
}

TEST_F(DrawingTest, WhatIsPaintedOverTheWorldLiesBelowTheScreens) {
    constexpr vec2u SIZE{160, 120};
    files_.write("test/page.lua",
                 R"(return ui.component(function() return { at = "fill", { at = "center", width = 1200, height = 300, background = "#00ff00" } } end))");
    tell();
    std::optional<TestUI> test;
    onMain([&] {
        test.emplace(vec2i{SIZE});
        test->open("test/page");
    });
    waitForPipelines();
    const auto shoot = [&] {
        onMain([&] {
            packet_.begin(packet_.number + 1);
            auto& scene = packet_.reuse<SceneView>();
            scene.camera = Camera::lookAt({0, 0, 10}, {0, 0, 0});
            auto& painter = UI::i().painter();
            painter.at(vec3f{0}).box({400, 900}, {.color = Color{"#ff0000"}}).at(vec3f{0}, {0, 500}).text("8", {.size = 300, .outline = 0});
            UI::i().draw(packet_);
        });
        Pixels pixels;
        const auto point = runFrame([&](GpuFrame& gpu_frame) {
            Assets::i().beginDrawing();
            Graph g{gpu_frame, cache_};
            const auto target = g.image("Target", {.format = Fmt::RGBA8_SRGB, .extent = SIZE});
            g.graphics("Background").color(target, Clear{});
            pass_.add(g, packet_, target);
            pixels = {g, target};
            g.execute();
        });
        return pixels.read(point);
    };
    std::ignore = shoot();
    waitForLetters();
    const auto pixels = shoot();
    const auto at = [&](u32 x, u32 y) { return glm::packUnorm4x8(pixels.at((usize{y} * SIZE.x) + x)); };
    EXPECT_EQ(at(80, 60), 0xFF00FF00U);
    EXPECT_EQ(at(80, 35), 0xFF0000FFU);
    EXPECT_EQ(at(40, 35), 0U);
    EXPECT_GT(std::ranges::count_if(pixels, [](const vec4f& pixel) { return pixel == vec4f{1.0F}; }), 20) << "Its letters come too.";
    if (COUNTS_ALLOCATIONS) {
        onMain([&] {
            const u32 before = threadAllocations();
            auto& painter = UI::i().painter();
            painter.at(vec3f{0}).box({400, 900}, {}).at(vec3f{0}, {0, 500}).text("8", {.size = 300, .outline = 0});
            packet_.begin(packet_.number + 1);
            UI::i().draw(packet_);
            EXPECT_EQ(threadAllocations(), before);
        });
    }
    onMain([&] { test.reset(); });
}

// The numbers of a table are those on the screen.
TEST_F(DrawingTest, ColorsAreExact) {
    waitForPipelines();
    ui::Frame frame{.size = {16, 16}, .clips = {{}}};
    for (u32 i = 0; i < 256; ++i) {
        const vec2f at(i % 16, i / 16);
        const u32 color = i | (255U - i) << 8U | (i ^ 0x55U) << 16U | 0xFF000000U;
        UiQuad quad{};
        quad.rect = quad.shape = {at, at + 1.0F};
        quad.colors = vec4u{color};
        quad.filled = quad.opacity = 1.0F;
        frame.quads.push_back(quad);
    }
    const auto pixels = draw(frame, BACKGROUND);
    for (u32 i = 0; i < 256; ++i) {
        ASSERT_EQ(glm::packUnorm4x8(pixels[i]), frame.quads[i].colors.x);
    }
}

// Everything on the way from a table to the screen: letters and pictures come when they are ready, and nobody waits for them.
TEST_F(DrawingTest, AScreenWithLettersAndPictures) {
    constexpr vec2u SIZE{640, 360};
    writePicture("red.png", {8, 8}, [](vec2u pixel) { return pixel.x < 4 ? RED : vec4u8{255, 255, 255, 128}; });
    files_.write("test/page.lua", R"(return ui.component(function() return { at = "fill", font = "test",
{ width = 24, height = 24, image = "red.png" }, { text = "a", font_size = 192, color = "#00FF00", outline = 16, outline_color = "#0000FF" }, { width = 30, height = 30, background = "#808080" } } end))");
    tell();
    std::optional<TestUI> test;
    onMain([&] { test.emplace(vec2i{SIZE} * 3); });  // A unit is a pixel then.
    EXPECT_EQ(UI::i().drawing_->painting_.colors_.ring, 0xFF24BFFBU) << "amber400";
    EXPECT_EQ(UI::i().drawing_->painting_.colors_.scroll_bar, 0x99B8A394U) << "slate400/60";
    waitForPipelines();
    const auto at = [&](const std::vector<vec4f>& pixels, vec2u pixel) { return glm::packUnorm4x8(pixels.at((usize{pixel.y} * SIZE.x * 3) + pixel.x)); };
    const vec2u gray{10, 24 + 230 + 10};
    {
        const NoWorkers nobody;
        onMain([&] { test->open("test/page"); });
        const auto pixels = draw(frame());
        EXPECT_EQ(at(pixels, gray), 0xFF808080U);
        EXPECT_EQ(at(pixels, {48, 24 + 150}), 0U) << "The letter is not there yet.";
        EXPECT_EQ(at(pixels, {4, 4}), 0U) << "The picture neither";
    }
    waitForLetters();
    const auto pixels = draw(frame());
    EXPECT_EQ(at(pixels, gray), 0xFF808080U);
    EXPECT_EQ(at(pixels, {4, 12}), 0xFF0000FFU);
    EXPECT_EQ(at(pixels, {20, 12}), 0x80BCBCBCU) << "Half of the light of white";
    // The letter goes from 12 to 84, and from 48 below the upper edge of its line to its foot at 192.
    for (const vec2u inside : {vec2u{16, 24 + 52}, {80, 24 + 52}, {16, 24 + 188}, {80, 24 + 188}, {48, 24 + 120}}) {
        EXPECT_EQ(at(pixels, inside), 0xFF00FF00U) << inside.x << " " << inside.y;
    }
    for (const vec2u around : {vec2u{4, 24 + 120}, {92, 24 + 120}, {48, 24 + 40}, {48, 24 + 200}}) {
        EXPECT_EQ(at(pixels, around), 0xFFFF0000U) << around.x << " " << around.y;
    }
    for (const vec2u outside : {vec2u{104, 24 + 120}, {48, 24 + 28}, {48, 24 + 212}}) {
        EXPECT_EQ(at(pixels, outside), 0U) << outside.x << " " << outside.y;
    }

    if (COUNTS_ALLOCATIONS) {
        onMain([&] {
            draw();
            const u32 before = threadAllocations();
            for (int i = 0; i < 10; ++i) {
                draw();
            }
            EXPECT_EQ(threadAllocations(), before) << "Nothing has changed.";
        });
    }
    onMain([&] { test.reset(); });
}

// Handlers of a game run after the layout, and what they change is only laid out in the next update.
TEST_F(DrawingTest, ATextThatIsAnotherOneAlready) {
    files_.write("test/page.lua", R"(return ui.component(function() return { at = "fill", font = "test", { text = live.text } } end))");
    tell();
    onMain([&] {
        TestUI test;
        UI::i().set("text", "abcdefgh");
        test.open("test/page");
        UI::i().set("text", "abcdefg");
        test.wait(0.02F);
        UI::i().set("text", "a");
        std::ignore = UI::i().core_->call("update");
        draw();
        EXPECT_EQ(packet_.find<ui::Frame>()->quads.size(), 7U);
        test.wait(0.02F);
        draw();
        EXPECT_EQ(packet_.find<ui::Frame>()->quads.size(), 1U);
        UI::i().resize({3840, 2160}, 1.0F);  // Every unit is where it was.
        test.wait(0.02F);
        const f32 before = packet_.find<ui::Frame>()->quads[0].soft;
        draw();
        EXPECT_FLOAT_EQ(packet_.find<ui::Frame>()->quads[0].soft, 2.0F * before);
    });
}

TEST_F(DrawingTest, AnotherFontWhileTheGameRuns) {
    const auto font = [](const char* name) { return Files::i().read(fmt::format("mle/fonts/{}.ttf", name)).value(); };
    const auto page = [&](const char* file) {
        files_.write(
            "test/page.lua",
            fmt::format(R"(return ui.component(function() return {{ at = "fill", font_size = 30, {{ font = "{}", text = "Quick 123" }} }} end))", file));
    };
    writeRaw("own.ttf", font("Inter-Regular"));
    page("own.ttf");
    tell();
    std::optional<TestUI> test;
    const auto show = [&](std::string_view changed) {
        tell();
        onMain([&] {
            if (!test) {
                test.emplace(vec2i{640, 360});
                test->open("test/page");
            }
            std::ignore = test->lua().reload({std::string{changed}});
            UI::i().runAll();
            test->wait(0.1F);
        });
        std::ignore = frame();
        waitForLetters();
        return draw(frame());
    };
    waitForPipelines();
    const auto before = show("");
    writeRaw("own.ttf", font("Inter-Bold"));
    const auto after = show("own.ttf");  // The same letters have the same numbers in this one.
    page("mle/fonts/Inter-Bold.ttf");
    const auto wanted = show("test/page.lua");
    const auto off = [&](const std::vector<vec4f>& picture) {
        f32 most = 0.0F;
        for (usize i = 0; i < wanted.size(); ++i) {
            most = std::max(most, glm::distance(picture.at(i), wanted[i]));
        }
        return most;
    };
    EXPECT_GT(off(before), 0.5F);
    EXPECT_LT(off(after), 0.02F);
    onMain([&] { test.reset(); });
}

// Against the letters of a rasteriser, which cannot be better at this size
TEST_F(DrawingTest, LettersCanBeRead) {
    constexpr std::string_view TEXT = "Hamburgefonstiv 0123456789 aeg@&%";
    files_.write("test/page.lua", R"(return ui.component(function() return { at = "fill", font_size = live.size, { name = "text", text = live.text } } end))");
    tell();
    std::optional<TestUI> test;
    onMain([&] {
        test.emplace();
        UI::i().set("size", 20.0F);
        UI::i().set("text", std::string{TEXT});
        test->open("test/page");
    });
    waitForPipelines();
    std::ignore = frame();
    waitForLetters();

    const Bytes file = Files::i().read("mle/fonts/Inter-Regular.ttf").value();
    stbtt_fontinfo font;
    ASSERT_NE(stbtt_InitFont(&font, file.data(), 0), 0);
    for (const f32 size : {12.0F, 14.0F, 16.0F, 20.0F, 28.0F, 48.0F, 96.0F}) {
        onMain([&] {
            UI::i().set("size", size);
            test->wait(0.1F);
        });
        const auto& shown = frame();
        const auto width = as<u32>(shown.size.x);
        const auto pixels = draw(shown);
        std::vector<f32> should(pixels.size());
        const u32 node = TestUI::find("text");
        ASSERT_NE(node, ui::NONE);
        const auto& text = UI::i().tree_[node].text;
        const f32 baseline = std::round(text.ascent() * size);
        for (const auto& place : text.places()) {
            const f32 scale = stbtt_ScaleForMappingEmToPixels(&font, size);
            const f32 x = as<f32>(place.x) * size;
            const f32 shift = x - std::floor(x);
            int left = 0;
            int top = 0;
            int right = 0;
            int bottom = 0;
            stbtt_GetGlyphBitmapBoxSubpixel(&font, as<int>(place.glyph), scale, scale, shift, 0, &left, &top, &right, &bottom);
            if (right <= left || bottom <= top) {
                continue;
            }
            Bytes letter(as<usize>(right - left) * as<usize>(bottom - top));
            stbtt_MakeGlyphBitmapSubpixel(&font, letter.data(), right - left, bottom - top, right - left, scale, scale, shift, 0, as<int>(place.glyph));
            for (int i = 0; i < as<int>(letter.size()); ++i) {
                const int px = as<int>(std::floor(x)) + left + (i % (right - left));
                const int py = as<int>(baseline) + top + (i / (right - left));
                if (px >= 0 && py >= 0) {
                    f32& pixel = should.at((as<usize>(py) * width) + as<usize>(px));
                    pixel = std::min(1.0F, pixel + (as<f32>(letter[as<usize>(i)]) / 255.0F));
                }
            }
        }
        const auto off = [&](usize moved) {
            f32 sum = 0.0F;
            f32 all = 0.0F;
            for (usize i = moved; i < pixels.size(); ++i) {
                sum += std::abs(pixels[i].a - should[i - moved]);
                all += should[i - moved];
            }
            return sum / all;
        };
        fmt::print("letters of {:2} pixels: {:.3f} off, {:.3f} when they are moved by a pixel to the right, {:.3f} downwards\n", size, off(0), off(1),
                   off(width));
        EXPECT_LT(off(0), 0.2F) << size;
        EXPECT_GT(off(1), 2.0F * off(0)) << size;
        EXPECT_GT(off(width), 2.0F * off(0)) << size;
    }
    onMain([&] { test.reset(); });
}
