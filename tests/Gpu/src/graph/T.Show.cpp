#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../GpuTest.h"
#include "mle/core/Console.h"
#include "mle/core/Logger.h"
#include "mle/gpu/Pipelines.h"
#include "mle/gpu/Readback.h"
#include "mle/gpu/Swapchain.h"
#include "mle/graph/Graph.h"
#include "mle/shaders/show.h"

// Without a window. The tests of the Engine program have one.

namespace {
/// A whole frame of a window with this size. declare(g) adds the passes.
template <typename F>
void runWindow(Swapchain& window, GraphCache& cache, vec2u size, F&& declare) {
    check(window.beginFrame(size));
    {
        Graph g{Gpu::i().frame(), cache};
        std::forward<F>(declare)(g);
        g.execute();
    }
    EXPECT_TRUE(window.endFrame().has_value());
}

std::vector<u32> pixelsOf(const Swapchain& window) {
    const auto bytes = unwrap(readback(*window.picture()));
    std::vector<u32> ret(bytes.size() / sizeof(u32));
    std::memcpy(ret.data(), bytes.data(), bytes.size());
    return ret;
}
}  // namespace

TEST(Show, KeepsEveryPixelOfAPictureWithTheSameSize) {
    const ImageCI ci{.name = "Photo", .format = Fmt::BGRA8_SRGB, .extent = {64, 33}};
    const auto pixels = testPixels(5, ci);
    const auto photo = unwrap(Gpu::i().upload(ci, pixels));
    ASSERT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    Swapchain window;
    GraphCache cache;
    runWindow(window, cache, ci.extent, [&](Graph& g) { g.show(g.import(*photo)); });
    EXPECT_TRUE(same(unwrap(readback(*window.picture())), pixels));
}

TEST(Show, TakesAnyPartWithColorsInAnySize) {
    Swapchain window;
    GraphCache cache;
    // 0.25 is 137 in sRGB, and there is nothing brighter than 1.
    for (const auto format : {Fmt::RGBA16F, Fmt::R11G11B10F, Fmt::RGBA32F}) {
        for (const vec2u size : {vec2u{2, 2}, vec2u{5, 3}, vec2u{1, 1}}) {
            runWindow(window, cache, size, [&](Graph& g) {
                const auto image = g.image("Image", {.format = format, .extent = {4, 4}, .mips = 2, .layers = 2});
                g.graphics("Other").color(image.mip(0).layer(1), Clear{});
                g.graphics("Draw").color(image.mip(1).layer(1), Clear{{0.25F, 0, 7, 1}});
                g.show(image.mip(1).layer(1));
            });
            EXPECT_EQ(window.picture()->extent(), size);
            EXPECT_EQ(pixelsOf(window), std::vector(as<usize>(size.x * size.y), 0xFF8900FF)) << enumName(format);
        }
    }
}

TEST(Show, NobodyDrawsForAWindowThatNobodySees) {
    auto& gpu = Gpu::i();
    Swapchain window;
    GraphCache cache;
    u32 drawn = 0;
    const auto declare = [&](Graph& g) {
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {4, 4}});
        g.graphics("Draw").color(image, Clear{}).run([&](Pass&) { ++drawn; });
        g.show(image);
    };
    runWindow(window, cache, {4, 4}, declare);
    EXPECT_EQ(drawn, 1U);
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Upload"}, Bytes(1000)));
    while (!buffer->ready()) {
        runWindow(window, cache, {0, 0}, declare);  // Loading goes on.
    }
    runWindow(window, cache, {4, 0}, declare);
    EXPECT_EQ(drawn, 1U);
    runFrame([&](GpuFrame& frame) {  // This frame has nothing to do with a window.
        Graph g{frame, cache};
        declare(g);
        g.execute();
    });
    EXPECT_EQ(drawn, 1U);
    runWindow(window, cache, {4, 4}, declare);
    EXPECT_EQ(drawn, 2U);
}

TEST(ShowDeathTest, StopsBeforeThePictureIsNonsense) {
    GraphCache cache;
    Swapchain window;
    runWindow(window, cache, {4, 4}, [](Graph& g) {  // What this one has shown does not count.
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {4, 4}});
        g.graphics("Draw").color(image, Clear{});
        g.show(image);
    });
    const auto expect = [&](std::string_view message, const auto& declare) { expectCrash([&] { runWindow(window, cache, {4, 4}, declare); }, message); };
    expect("'Depth' cannot be shown", [](Graph& g) { g.show(g.image("Depth", {.format = Fmt::D32F, .extent = {4, 4}})); });
    expect("'Ids' cannot be shown", [](Graph& g) { g.show(g.image("Ids", {.format = Fmt::R32_UINT, .extent = {4, 4}})); });
    expect("'Chain' cannot be shown", [](Graph& g) { g.show(g.image("Chain", {.format = Fmt::RGBA8, .extent = {4, 4}, .mips = 2})); });
    expect("pass 'Show' needs what is in 'Nothing'", [](Graph& g) { g.show(g.image("Nothing", {.format = Fmt::RGBA8, .extent = {4, 4}})); });
    expect("must show() something", [](Graph&) {});
}

// graph.show

namespace {
/// Settings until the end of the scope
class Showing final {
  public:
    MLE_NO_COPY_MOVE(Showing)
    explicit Showing(std::string_view image, std::string_view scale = "1") {
        EXPECT_EQ(Console::i().run(fmt::format("graph.show {}", image)), Result::OK);
        EXPECT_EQ(Console::i().run(fmt::format("graph.show_scale {}", scale)), Result::OK);
    }
    ~Showing() {
        EXPECT_EQ(Console::i().run("graph.show off"), Result::OK);
        EXPECT_EQ(Console::i().run("graph.show_scale 1"), Result::OK);
    }
};
constexpr u32 BLACK = 0xFF000000;
/// 0.25 and 1 in sRGB, blue first
constexpr u32 grey(bool full) {
    return full ? 0xFFFFFFFF : 0xFF898989;
}
}  // namespace

TEST(GraphShow, ShowsAnyImageOfTheFrameInTheWindow) {
    const auto atlas = unwrap(Gpu::i().upload(ImageCI{.name = "Atlas", .format = Fmt::R8, .extent = {2, 1}}, Bytes{0, 255}));
    ASSERT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    Swapchain window;
    GraphCache cache;
    const auto show = [&](std::string_view name, std::string_view scale, vec2u size) {
        const Showing showing{name, scale};
        runWindow(window, cache, size, [&](Graph& g) {
            const auto scene = g.image("Scene", {.format = Fmt::RGBA16F, .extent = {2, 2}, .mips = 2, .layers = 2});
            const auto depth = g.image("Depth", {.format = Fmt::D32F, .extent = {2, 2}});
            const auto ids = g.image("Ids", {.format = Fmt::R32_UINT, .extent = {2, 2}});
            const auto finished = g.image("Finished", {.format = Fmt::RGBA8, .extent = {2, 2}});
            (void)g.import(*atlas);
            // Nobody but graph.show needs these.
            g.graphics("Sky").color(scene.mip(0).layer(1), Clear{{128, 0, 32, 1}});
            g.graphics("Far").color(scene.mip(1).layer(1), Clear{{0, 0.25F, 0, 1}});
            g.graphics("Ground").depth(depth, Clear{vec4f{0.0625F}});
            g.graphics("Pick").color(ids, Clear{{2, 0, 0, 0}});
            g.graphics("Finish").color(finished, Clear{});
            g.show(finished);
        });
        return pixelsOf(window);
    };
    const std::vector nothing(4, 0U);
    EXPECT_EQ(show("off", "1", {2, 2}), nothing) << "the finished picture";
    EXPECT_EQ(show("Scene:0:1", "0.0078125", {2, 2}), std::vector(4, 0xFFFF0089)) << "bright colors, made darker";
    EXPECT_EQ(show("Scene:1:1", "1", {2, 2}), std::vector(4, 0xFF008900)) << "the only pixel of a mip";
    EXPECT_EQ(show("Depth", "4", {2, 2}), std::vector(4, grey(false))) << "a dark depth, made brighter";
    EXPECT_EQ(show("Ids", "0.125", {2, 2}), std::vector(4, grey(false))) << "whole numbers";
    EXPECT_EQ(show("Atlas", "1", {4, 4}), (std::vector{BLACK, BLACK, BLACK, BLACK,            //
                                                       BLACK, BLACK, grey(true), grey(true),  //
                                                       BLACK, BLACK, grey(true), grey(true),  //
                                                       BLACK, BLACK, BLACK, BLACK}))
        << "keeps its shape in a window with another one";
    for (const auto* wrong : {"Scene", "Scene:0", "Scene:2:1", "Scene:0:2", "Scene:x:1", "Scene:0:1:0", "Scene:-1:1", ":", "scene:0:1", "Sky"}) {
        EXPECT_EQ(show(wrong, "1", {2, 2}), nothing) << wrong;
    }
}

TEST(GraphShow, SaysOnceWhatIsThereWhenTheImageIsNot) {
    Swapchain window;
    GraphCache cache;
    const auto run = [&](std::string_view name) {
        const Showing showing{name};
        for (u32 frame = 0; frame < 3; ++frame) {
            runWindow(window, cache, {2, 2}, [&](Graph& g) {
                const auto finished = g.image("Finished", {.format = Fmt::RGBA8, .extent = {2, 2}, .mips = 2});
                g.graphics("Finish").color(finished.mip(0), Clear{});
                g.show(finished.mip(0));
            });
        }
    };
    const auto count = [](std::string_view text) {
        const auto lines = Logger::i().recentLines(100);
        return std::ranges::count_if(lines, [&](const std::string& line) { return line.contains(text); });
    };
    static u32 round = 0;  // The log still has the lines of the last time.
    const auto bloom = fmt::format("Blom{}", ++round);
    const auto sky = fmt::format("Skye{}", round);
    run(bloom);
    EXPECT_EQ(count(fmt::format("nothing has drawn '{}' before show(). These images are there:\n    Finished, 2 mips, 1 layers", bloom)), 1);
    run(sky);
    EXPECT_EQ(count(sky + "' before"), 1);
    run("off");
    run(sky);
    EXPECT_EQ(count(sky + "' before"), 2) << "somebody tries it again";
}

TEST(GraphShow, ShowsTheFinishedPictureUntilItCanShowTheOther) {
    const auto atlas = unwrap(Gpu::i().upload(ImageCI{.name = "Atlas", .format = Fmt::R8, .extent = {1, 1}}, Bytes{255}));
    ASSERT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    Swapchain window;
    GraphCache cache;
    const Showing showing{"Atlas"};
    const auto show = [&] {
        runWindow(window, cache, {1, 1}, [&](Graph& g) {
            const auto finished = g.image("Finished", {.format = Fmt::RGBA8, .extent = {1, 1}});
            (void)g.import(*atlas);
            g.graphics("Finish").color(finished, Clear{});
            g.show(finished);
        });
        return pixelsOf(window).front();
    };
    EXPECT_EQ(show(), grey(true));

    const auto upload = std::exchange(atlas->first_upload_, UploadId{max<u64>()});
    EXPECT_EQ(show(), 0U) << "it is still on its way to the card";
    atlas->first_upload_ = upload;

    const auto pipeline = Pipelines::i().add<ShowPC>(ComputeCI{.name = "graph.show", .shader = "mle/shaders/show.comp"});
    const auto* code = pipeline.pipeline_->code.exchange(nullptr);
    EXPECT_EQ(show(), 0U) << "a mod has broken the shader";
    pipeline.pipeline_->code = code;
    EXPECT_EQ(show(), grey(true));
}

// What a history has now, and not what it had in the last frame, which has the same name.
TEST(GraphShow, ShowsTheNewImageOfAHistory) {
    Swapchain window;
    GraphCache cache;
    const Showing showing{"Lit"};
    for (u32 frame = 0; frame < 4; ++frame) {
        runWindow(window, cache, {1, 1}, [&](Graph& g) {
            const auto lit = g.history("Lit", {.format = Fmt::RGBA16F, .extent = {1, 1}, .clear = vec4f{1}});
            const auto finished = g.image("Finished", {.format = Fmt::RGBA8, .extent = {1, 1}});
            g.graphics("Light").color(lit.cur, Clear{vec4f{frame % 2 == 0 ? 0.25F : 0.0F}});
            g.graphics("Finish").color(finished, Clear{});
            g.show(finished);
        });
        EXPECT_EQ(pixelsOf(window).front(), frame % 2 == 0 ? grey(false) : BLACK) << frame;
    }
}

// The card is lost

namespace {
/// Drivers for real cards have VK_AMD_buffer_marker. The software driver does everything in order, so for it this is the same.
class WithMarkers final {
  public:
    MLE_NO_COPY_MOVE(WithMarkers)
    WithMarkers() {
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdWriteBufferMarkerAMD = [](VkCommandBuffer cmd, VkPipelineStageFlagBits, VkBuffer to, u64 offset, u32 mark) {
            if (passes_left_ > 0) {
                --passes_left_;
                VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdFillBuffer(cmd, to, offset, sizeof(mark), mark);
            }
        };
        Gpu::i().extras_.buffer_marker = true;
    }
    ~WithMarkers() {
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdWriteBufferMarkerAMD = old_;
        Gpu::i().extras_.buffer_marker = had_;
    }

    /// The card stops after so many.
    static inline u32 passes_left_ = 0;

  private:
    PFN_vkCmdWriteBufferMarkerAMD old_ = VULKAN_HPP_DEFAULT_DISPATCHER.vkCmdWriteBufferMarkerAMD;
    bool had_ = Gpu::i().extras_.buffer_marker;
};
}  // namespace

TEST(LostCard, TheLogSaysWhichPassItWas) {
    const auto lose = [](u32 passes, u32 frames) {
        const WithMarkers markers;
        WithMarkers::passes_left_ = passes;
        GraphCache cache;
        for (u32 frame = 0; frame < frames; ++frame) {
            runFrame([&](GpuFrame& f) {
                Graph g{f, cache};
                const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {4, 4}});
                g.graphics("Draw").color(image, Clear{}).keep();
                for (u32 i = 0; i < 2; ++i) {
                    g.graphics("Blur", i).color(image, Keep{}).keep().run([](Pass&) {});
                }
                g.execute();
            });
        }
        EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
        check(Gpu::i().queue().wait(Gpu::i().queue().last_, FOREVER));
        auto ret = cache.lastWork();
        ret.resize(ret.find(" of frame"));
        return ret;
    };
    EXPECT_EQ(lose(0, 1), "The card has not finished any pass of the last frames, and it stopped in 'Draw'");
    EXPECT_EQ(lose(2, 1), "The last pass that the card has finished is 'Blur 0', and it stopped in 'Blur 1'");
    EXPECT_EQ(lose(3, 2), "The last pass that the card has finished is 'Blur 1', and it stopped in 'Draw'");
    EXPECT_EQ(lose(3 * 7 + 1, 9), "The last pass that the card has finished is 'Draw', and it stopped in 'Blur 0'") << "The memory is used again.";
}

// An upload can end the work of the card too, and then the frame that is just made never gets there.
TEST(LostCard, TheLogDoesNotBlameAPassThatTheCardNeverGot) {
    auto& gpu = Gpu::i();
    const WithMarkers markers;
    WithMarkers::passes_left_ = NO_INDEX;
    GraphCache cache;
    EXPECT_EQ(cache.lastWork(), "The card had no passes to work on.");
    const auto declare = [&](Literal name) {
        Graph g{gpu.frame(), cache};
        g.graphics(name).color(g.image("Image", {.format = Fmt::RGBA8, .extent = {4, 4}}), Clear{}).keep();
        g.execute();
    };
    check(gpu.wait(runFrame([&](GpuFrame&) { declare("Sent"); }), FOREVER));
    check(gpu.beginFrame(FOREVER));
    declare("Lost");
    gpu.lost_ = true;
    EXPECT_FALSE(gpu.endFrame().has_value());
    gpu.lost_ = false;  // It was not true.
    EXPECT_EQ(cache.lastWork(), "The last pass that the card has finished is 'Sent', and it had no other one.");
}
