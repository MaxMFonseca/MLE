#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "GraphTest.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"
#include "mle/gpu/Readback.h"
#include "mle/gpu/Swapchain.h"

namespace {
constexpr vec4f RED{1, 0, 0, 1};
constexpr vec4f GREEN{0, 1, 0, 1};
constexpr vec4f BLUE{0, 0, 1, 1};
constexpr u32 RED_PIXEL = 0xFF0000FF;
constexpr u32 GREEN_PIXEL = 0xFF00FF00;
constexpr u32 BLUE_PIXEL = 0xFFFF0000;

ImageHnd makeImage(const std::string& name, vec2u extent, Fmt format = Fmt::RGBA8) {
    return unwrap(Gpu::i().create(ImageCI{.name = name, .format = format, .extent = extent, .use = ImageUseFlagBits::TARGET}));
}
BufferHnd makeLog(u64 size) {
    return unwrap(Gpu::i().create(BufferCI{.name = "Log", .size = size, .readback = true}));
}
/// The pixels when the card has finished this frame
std::vector<u32> pixelsIn(const Buffer& log, const GpuPoint& point) {
    check(Gpu::i().wait(point, FOREVER));
    std::vector<u32> ret(log.size() / sizeof(u32));
    std::memcpy(ret.data(), log.data(), log.size());
    return ret;
}

/// The profiler belongs to the main thread.
void collect() {
    threads::setCurrent(ThreadRole::MAIN, "main");
    Profiler::i().collect();
    threads::setCurrent(ThreadRole::RENDER, "main");
}

/// Draws a color over a part of the target of a pass.
void fill(Pass& p, vk::Rect2D rect, const vec4f& color) {
    const vk::ClearAttachment clear{
        .aspectMask = vk::ImageAspectFlagBits::eColor,
        .clearValue = {.color = {.float32 = std::array{color.x, color.y, color.z, color.w}}},
    };
    p.vk().clearAttachments(clear, vk::ClearRect{.rect = rect, .layerCount = 1});
}
}  // namespace

TEST(Graph, DrawsKeepsAndCopies) {
    GraphCache cache;
    const auto log = makeLog(4 * sizeof(u32));
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {4, 4}, .mips = 2});
        g.graphics("Ground").color(image.mip(1), Clear{RED});
        g.graphics("Tree").color(image.mip(1), Keep{}).run([](Pass& p) { fill(p, {.offset = {1, 0}, .extent = {1, 1}}, GREEN); });
        g.copy(image.mip(1), g.import(*log));
    });
    EXPECT_EQ(pixelsIn(*log, point), (std::vector{RED_PIXEL, GREEN_PIXEL, RED_PIXEL, RED_PIXEL}));
}

TEST(Graph, CopiesWholeImagesWithAllMipsAndLayers) {
    auto& gpu = Gpu::i();
    GraphCache cache;
    const ImageCI ci{.name = "Texture", .format = Fmt::RGBA8, .extent = {5, 3}, .mips = 3, .layers = 2};
    const auto pixels = testPixels(1, ci);
    const auto from = unwrap(gpu.upload(ci, pixels));
    const auto to = unwrap(gpu.create(ci));
    const auto log = makeLog(pixels.size());
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = ci.extent, .mips = ci.mips, .layers = ci.layers});
        g.copy(g.import(*from), image);
        g.copy(image, g.import(*to));
        g.copy(g.import(*to), g.import(*log));
    });
    check(gpu.wait(point, FOREVER));
    EXPECT_TRUE(same({log->data(), log->size()}, pixels));
    expectPixels(*to, pixels);
    expectPixels(*from, pixels);
}

TEST(Graph, DepthIsClearedTestedAndCopied) {
    GraphCache cache;
    const auto log = makeLog(sizeof(f32));
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto depth = g.image("Depth", {.format = Fmt::D32F, .extent = {1, 1}});
        const auto color = g.image("Color", {.format = Fmt::RGBA16F, .extent = {1, 1}});
        g.graphics("Clear").depth(depth, Clear{vec4f{0.25F}});
        g.graphics("Test").depthRead(depth).color(color, Clear{}).keep();
        g.copy(depth, g.import(*log));
    });
    EXPECT_EQ(std::bit_cast<f32>(pixelsIn(*log, point).front()), 0.25F);
}

// Whole numbers have to arrive as such, not as the bits of a float.
TEST(Graph, ClearsWholeNumbers) {
    GraphCache cache;
    const auto log = makeLog(4 * sizeof(u32));
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto ids = g.image("Ids", {.format = Fmt::RGBA32_UINT, .extent = {1, 1}});
        g.graphics("Clear").color(ids, Clear{{7, 8, as<f32>(NO_INDEX), -1}});
        g.copy(ids, g.import(*log));
    });
    EXPECT_EQ(pixelsIn(*log, point), (std::vector{7U, 8U, NO_INDEX, 0U}));
}

TEST(Graph, ImportedImagesKeepTheirPixelsBetweenFramesAndUploads) {
    auto& gpu = Gpu::i();
    GraphCache cache;
    const auto screen = makeImage("Screen", {2, 1});
    EXPECT_FALSE(screen->filled());
    runGraph(cache, [&](Graph& g) { g.graphics("First").color(g.import(*screen), Clear{RED}); });
    EXPECT_TRUE(screen->filled());
    // Uploads expect the layout in which a graph leaves its images.
    ASSERT_TRUE(gpu.upload(*screen, {.offset = {1, 0}, .extent = {1, 1}}, toBytes(std::vector{GREEN_PIXEL})).has_value());
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    const auto log = makeLog(2 * sizeof(u32));
    const auto point = runGraph(cache, [&](Graph& g) { g.copy(g.import(*screen), g.import(*log)); });
    EXPECT_EQ(pixelsIn(*log, point), (std::vector{RED_PIXEL, GREEN_PIXEL}));
}

TEST(Graph, HistoryOverTenFramesWithASkippedOneAndANewSize) {
    GraphCache cache;
    const auto log = makeLog(sizeof(vec4f));
    f32 expected = 0;
    for (u32 frame = 0; frame < 10; ++frame) {
        if (frame == 4) {
            runGraph(cache, [](Graph&) {});  // Nobody asks for it.
        }
        const u32 size = frame < 7 ? 2 : 3;
        const bool is_new = frame == 0 || frame == 4 || frame == 7;
        const auto point = runGraph(cache, [&](Graph& g) {
            const auto lit = g.history("Lit", {.format = Fmt::RGBA32F, .extent = {size, size}, .clear = vec4f{0.5F}});
            EXPECT_EQ(lit.prev_valid, !is_new) << frame;
            g.graphics("Draw").color(lit.cur, Clear{vec4f{as<f32>(frame)}});
            g.copy("Look").from(lit.prev).to(g.import(*log)).run([prev = lit.prev, to = g.import(*log)](Pass& p) {
                p.copy(p.image(prev), {.extent = {1, 1}}, p.buffer(to).vk(), 0);
            });
        });
        EXPECT_EQ(std::bit_cast<f32>(pixelsIn(*log, point).front()), is_new ? 0.5F : expected) << frame;
        expected = as<f32>(frame);
    }
}

TEST(Graph, AHistoryThatNobodyDrawsIsForgotten) {
    GraphCache cache;
    const GraphHistoryCI ci{.format = Fmt::D32F, .extent = {4, 4}, .layers = 2};
    const auto declare = [&](u32 layers, bool expected) {
        runGraph(cache, [&](Graph& g) {
            const auto depth = g.history("Depth", ci);
            EXPECT_EQ(depth.prev_valid, expected);
            for (u32 layer = 0; layer < layers; ++layer) {
                g.graphics("Draw", layer).depth(depth.cur.layer(layer), Clear{});
            }
        });
    };
    declare(2, false);
    declare(0, true);
    declare(2, false);
    declare(1, true);
    declare(2, false);  // The second layer had nothing.
    runFrame([](GpuFrame&) {});
    declare(2, false);  // The frame before this one had no graph at all.
    declare(2, true);
}

TEST(Graph, AHistoryCanBeUsedInAnotherWayInEveryFrame) {
    GraphCache cache;
    std::vector<vk::Image> seen;
    for (u32 frame = 0; frame < 12; ++frame) {
        runGraph(cache, [&](Graph& g) {
            const auto lit = g.history("Lit", {.format = Fmt::R32F, .extent = {4, 4}});
            const auto see = [&seen, cur = lit.cur](Pass& p) { seen.push_back(p.image(cur).vk()); };
            if (frame % 3 == 0) {
                g.graphics("Draw").color(lit.cur, Clear{}).run(see);
            } else {
                g.compute("Compute").write(lit.cur).run(see);
            }
            const auto now = g.image("Now", {.format = Fmt::D32F, .extent = {4, 4}});
            const auto depth = g.history("Depth", {.format = Fmt::D32F, .extent = {4, 4}});
            g.graphics("Clear").depth(now, Clear{});
            g.copy(now, depth.cur);
            g.graphics("Test").depthRead(depth.prev).keep().run([](Pass&) {});
        });
    }
    for (usize i = 6; i < seen.size(); ++i) {
        EXPECT_EQ(seen[i], seen[i - 2]) << "The images can do everything by now, so nobody makes new ones.";
    }
}

TEST(Graph, ImagesAreSharedAndUsedAgain) {
    GraphCache cache;
    const auto log = makeLog(2 * sizeof(u32));
    std::vector<vk::Image> seen;
    const auto declare = [&](u32 size) {
        return [&, size](Graph& g) {
            const auto a = g.image("A", {.format = Fmt::RGBA8, .extent = {size, 1}});
            const auto b = g.image("B", {.format = Fmt::RGBA8, .extent = {size, 1}});
            const auto look = [&](const GraphImage& image, u64 offset) {
                g.copy("Look").from(image).to(g.import(*log)).run([&seen, image, offset, to = g.import(*log)](Pass& p) {
                    p.copy(p.image(image), {.extent = {1, 1}}, p.buffer(to).vk(), offset);
                    seen.push_back(p.image(image).vk());
                });
            };
            g.graphics("A").color(a, Clear{RED});
            look(a, 0);
            g.graphics("B").color(b, Clear{BLUE});
            look(b, sizeof(u32));
        };
    };
    const auto point = runGraph(cache, declare(16));
    EXPECT_EQ(pixelsIn(*log, point), (std::vector{RED_PIXEL, BLUE_PIXEL}));
    runGraph(cache, declare(16));
    EXPECT_EQ(seen, std::vector(4, seen.front()));
    EXPECT_EQ(cache.memory(), 16 * sizeof(u32));

    // While somebody pulls at the window, every frame has another size.
    runFrames();
    const u64 before = Gpu::i().memory().used;
    for (u32 size = 17; size < 100; ++size) {
        runGraph(cache, declare(size));
        EXPECT_LE(cache.memory(), u64{4} * size * sizeof(u32));
    }
    for (u32 i = 0; i < 4; ++i) {
        runGraph(cache, declare(16));
    }
    EXPECT_EQ(cache.memory(), 16 * sizeof(u32));
    runFrames();
    EXPECT_EQ(Gpu::i().memory().used, before);
}

TEST(Graph, TinyWindowsStillHaveAllMips) {
    GraphCache cache;
    runGraph(cache, [](Graph& g) {
        const vec2u window{3, 1};
        const auto bloom = g.image("Bloom", {.format = Fmt::RGBA8, .extent = window / 4U, .mips = 5});
        EXPECT_EQ(bloom.extent(), vec2u(16, 16));
        for (u32 mip = 0; mip < 5; ++mip) {
            g.graphics("Clear", mip).color(bloom.mip(mip), Clear{}).keep();
        }
        const auto half = g.image("Half", {.format = Fmt::RGBA8, .extent = window / 2U});
        EXPECT_EQ(half.extent(), vec2u(1, 1));
        g.graphics("Clear").color(half, Clear{}).keep();
    });
}

TEST(Graph, FunctionsLiveUntilTheGraphIsGone) {
    GraphCache cache;
    const auto value = std::make_shared<int>(0);
    const auto declare = [&](Graph& g) {
        for (u32 i = 0; i < 1000; ++i) {
            g.copy("Small").run([byte = as<u8>(i)](Pass&) { (void)byte; });  // The next one has to begin at a multiple of 8 all the same.
            const std::array<u64, 20> large{i};                              // More than one block of memory in all
            auto pass = g.copy("Pass", i);
            if (i % 2 == 0) {
                pass.keep();
            }
            pass.run([value, large, i](Pass&) { *value += large.front() == i && rAs<usize>(&large) % alignof(u64) == 0 ? 1 : 0; });
        }
    };
    runGraph(cache, declare);
    EXPECT_EQ(*value, 500);
    EXPECT_EQ(value.use_count(), 1);
    runFrame([&](GpuFrame& frame) {
        Graph g{frame, cache};
        declare(g);
        EXPECT_EQ(value.use_count(), 1001);
    });
    EXPECT_EQ(*value, 500) << "without execute() nothing happens";
    EXPECT_EQ(value.use_count(), 1);
}

TEST(Graph, NeedsNoNewMemoryEveryTime) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count.";
    }
    const WithoutGpu stopped;  // The validation layer needs a lot.
    const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::OFF}};
    const ServiceScope<Pipelines> pipelines_scope;
    const auto half = Pipelines::i().add<HalfPC>(ComputeCI{.name = "Half", .shader = "shaders/half.comp"});
    const auto draw = Pipelines::i().add<CornersPC>(
        GraphicsCI{.name = "Image", .vert = "shaders/corners.vert", .frag = "shaders/image.frag", .colors = {Fmt::RGBA8}, .depth = Fmt::D32F});
    GraphCache cache;
    const auto screen = makeImage("Screen", {64, 64});
    const auto declare = [&](Graph& g) {
        const auto lit = g.history("A name that is longer than what fits into a std::string", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 3});
        const auto bloom = g.image("Bloom", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 6});
        const auto depth = g.image("Depth", {.format = Fmt::D32F, .extent = {64, 64}});
        const auto numbers = g.buffer("Numbers", 64);
        g.copy(lit.prev, lit.cur);
        g.copy("Fill").to(numbers).run([=](Pass& p) { p.vk().fillBuffer(p.buffer(numbers).vk(), 0, vk::WholeSize, 0); });
        for (u32 mip = 0; mip < 6; ++mip) {
            const std::array<u64, 30> data{mip};
            const auto src = mip == 0 ? lit.cur.mip(0) : bloom.mip(mip - 1);
            const auto dst = bloom.mip(mip);
            g.compute("Another name that is too long for a std::string", mip).sample(src).write(dst).run([=](Pass& p) {
                p.view(data);
                p.dispatch(half, {.from = p.tex(src), .to = p.img(dst), .size = vec2f{dst.extent()}}, p.groups(dst));
            });
        }
        g.graphics("Draw").sample(bloom).read(numbers).indirect(numbers).depth(depth, Clear{}).color(g.import(*screen), Clear{}).run([=](Pass& p) {
            const auto corners = Gpu::i().frame().alloc<Corner>(6);
            corners.cpu[0] = {.pos = {}, .depth = 0, .color = {0, 0, p.tex(bloom), 0}};
            EXPECT_NE(p.addr(numbers), 0U);
            p.bind(draw, {.corners = corners.gpu});
            p.draw(6);
            p.drawIndirect(numbers, 0, 1);
        });
        g.copy("Look").from(bloom.mips(1, 5)).keep().run([](Pass&) {});
        g.show(bloom.mip(1));
    };
    Swapchain window;
    const auto run = [&](u32 frames) {
        for (u32 i = 0; i < frames; ++i) {
            check(window.beginFrame({64, 64}));
            Graph g{Gpu::i().frame(), cache};
            declare(g);
            g.execute();
            EXPECT_TRUE(window.endFrame().has_value());
        }
    };
    waitForPipelines();
    run(9);
    collect();  // So there is space for everything that is measured below.
    const u32 before = threadAllocations();
    run(50);
    EXPECT_EQ(threadAllocations(), before);
}

// Mistakes that only show when it runs. Each message has to name what is wrong and where.
TEST(GraphDeathTest, StopsBeforeTheCardGetsNonsense) {
    GraphCache cache;
    const auto plain = unwrap(Gpu::i().create(ImageCI{.name = "Plain", .format = Fmt::RGBA8, .extent = {4, 4}}));
    const auto expect = [&](std::string_view message, const auto& declare) { expectCrash([&] { runGraph(cache, declare); }, message); };
    expect("the image 'Plain' was not made with .use = TARGET", [&](Graph& g) { g.graphics("Draw").color(g.import(*plain), Clear{}); });
    expect("pass 'Empty' does nothing, because it has no target or no run()", [](Graph& g) { g.compute("Empty").keep(); });
    expect("pass 'Nowhere' does nothing, because it has no target or no run()", [](Graph& g) { g.graphics("Nowhere").keep().run([](Pass&) {}); });
    expect("pass 'Forgotten' does nothing, because it has no target or no run()", [](Graph& g) {
        const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {4, 4}});
        g.graphics("Forgotten").color(image, Discard{}).keep();
    });
    expect("pass 'Deep' can have 8 colors and one depth, not more", [](Graph& g) {
        const GraphImageCI depth{.format = Fmt::D32F, .extent = {4, 4}};
        g.graphics("Deep").depth(g.image("First", depth), Clear{}).depth(g.image("Second", depth), Clear{}).keep();
    });
    expect("pass 'Second' comes too late", [](Graph& g) { g.copy("First").keep().run([&g](Pass&) { g.compute("Second"); }); });
}

// Times

namespace {
struct Row {
    std::string name;
    usize depth;
    bool operator==(const Row&) const = default;
};
/// What the profiler knows of the graphics card since it began
std::vector<Row> gpuRows() {
    std::vector<Row> ret;
    for (const auto& thread : Profiler::i().rows()) {
        for (const auto& row : thread.name == "GPU" ? thread.rows : std::vector<Profiler::Row>{}) {
            ret.push_back({row.name, row.depth});
        }
    }
    return ret;
}
}  // namespace

TEST(Graph, MeasuresEveryPass) {
    auto& gpu = Gpu::i();
    for (const bool calibrated : {true, false}) {
        const bool can = std::exchange(gpu.extras_.calibrated_timestamps, calibrated && gpu.extras_.calibrated_timestamps);
        GraphCache cache;
        const auto image = makeImage("Large", {1024, 1024});
        collect();
        Profiler::i().threads_.clear();  // Without what other tests have measured
        const auto start = PerfClock::now();
        for (u32 frame = 0; frame < 5; ++frame) {
            runGraph(cache, [&](Graph& g) {
                EXPECT_EQ(cache.times().empty(), frame <= FRAMES_IN_FLIGHT) << "Nobody waits for the card.";
                const auto target = g.import(*image);
                g.graphics("Clear").color(target, Clear{});
                g.copy("Nobody").to(g.image("Nobody", {.format = Fmt::RGBA8, .extent = {1, 1}}));
                for (u32 i = 0; i < 3; ++i) {
                    g.graphics("Part", i).color(target, Keep{}).run([](Pass&) {});
                }
                g.graphics("Clear").color(target, Keep{}).run([](Pass&) {});
            });
        }
        const auto times = cache.times();
        ASSERT_EQ(times.size(), 5U);
        EXPECT_STREQ(times[0].name.text, "Clear");
        EXPECT_EQ(times[0].number, NO_INDEX);
        EXPECT_STREQ(times[3].name.text, "Part");
        EXPECT_EQ(times[3].number, 2U);
        f32 sum = 0;
        for (const auto& time : times) {
            EXPECT_GE(time.ms, 0.0F);
            sum += time.ms;
        }
        EXPECT_GT(sum, 0.0F);
        EXPECT_GE(cache.times_.end_, start);
        EXPECT_LE(cache.times_.end_, PerfClock::now());

        collect();
        EXPECT_EQ(gpuRows(), (std::vector<Row>{{"Frame", 0}, {"Clear", 1}, {"Part", 1}, {"0", 2}, {"1", 2}, {"2", 2}}));
        gpu.extras_.calibrated_timestamps = can;
    }
}

TEST(Graph, ManyGraphsInAFrameDoNotDisturbEachOther) {
    GraphCache cache;
    const auto image = makeImage("Image", {16, 16});
    std::vector<vk::Image> lit;
    std::vector<std::string> times;
    for (u32 frame = 0; frame < 6; ++frame) {
        runFrame([&](GpuFrame& f) {
            for (const auto name : {Literal{"World"}, Literal{"Portrait"}, Literal{"Item"}, Literal{"Spell"}, Literal{"Minimap"}, Literal{"Map"}}) {
                Graph g{f, cache};
                if (std::string_view{name.text} == "World") {
                    const auto [prev, cur, prev_valid] = g.history("Lit", {.format = Fmt::RGBA8, .extent = {4, 4}});
                    EXPECT_EQ(prev_valid, frame > 0);
                    g.graphics("Light").color(cur, Clear{}).run([&lit, cur = cur](Pass& p) { lit.push_back(p.image(cur).vk()); });
                }
                g.graphics(name).color(g.import(*image), Clear{});
                g.execute();
                if (!cache.times().empty()) {
                    times.emplace_back(cache.times().back().name.text);
                }
            }
        });
    }
    EXPECT_EQ(lit[5], lit[1]) << "It has two images, and nobody drops them.";
    // All of them are finished when the frame is, so the last one is what is seen.
    ASSERT_FALSE(times.empty());
    EXPECT_TRUE(std::ranges::all_of(times, [](const auto& name) { return name == "Map"; }));
    EXPECT_LE(cache.times_.running_.size() + cache.times_.free_.size(), 6 * (FRAMES_IN_FLIGHT + 1));
}

// What the driver gets. Pictures of a software driver show no difference, and the validation layer finds only mistakes against its rules.

namespace {
struct Seen {
    std::vector<std::string> labels;
    std::vector<vk::Rect2D> areas;  // Of drawing and of the scissor
    std::vector<vk::Viewport> viewports;
    std::vector<VkMemoryBarrier2> memory;
    std::vector<VkImageMemoryBarrier2> images;
    std::vector<VkRenderingAttachmentInfo> colors;
    std::vector<VkRenderingAttachmentInfo> depths;
};
Seen seen_;

/// Calls no driver, but remembers what it would have got.
class Watch final {
  public:
    MLE_NO_COPY_MOVE(Watch)
    Watch() {
        seen_ = {};
        auto& driver = VULKAN_HPP_DEFAULT_DISPATCHER;
        driver.vkCmdBeginDebugUtilsLabelEXT = [](VkCommandBuffer, const VkDebugUtilsLabelEXT* label) { seen_.labels.emplace_back(label->pLabelName); };
        driver.vkCmdEndDebugUtilsLabelEXT = [](VkCommandBuffer) {};
        driver.vkCmdPipelineBarrier2 = [](VkCommandBuffer, const VkDependencyInfo* info) {
            seen_.memory.insert(seen_.memory.end(), info->pMemoryBarriers, info->pMemoryBarriers + info->memoryBarrierCount);
            seen_.images.insert(seen_.images.end(), info->pImageMemoryBarriers, info->pImageMemoryBarriers + info->imageMemoryBarrierCount);
        };
        driver.vkCmdSetViewport = [](VkCommandBuffer, u32, u32, const VkViewport* viewport) { seen_.viewports.push_back(*rAs<const vk::Viewport*>(viewport)); };
        driver.vkCmdSetScissor = [](VkCommandBuffer, u32, u32, const VkRect2D* scissor) { seen_.areas.push_back(*rAs<const vk::Rect2D*>(scissor)); };
        driver.vkCmdBeginRendering = [](VkCommandBuffer, const VkRenderingInfo* info) {
            seen_.areas.push_back(rAs<const vk::RenderingInfo*>(info)->renderArea);
            seen_.colors.insert(seen_.colors.end(), info->pColorAttachments, info->pColorAttachments + info->colorAttachmentCount);
            if (info->pDepthAttachment != nullptr) {
                seen_.depths.push_back(*info->pDepthAttachment);
            }
        };
        driver.vkCmdEndRendering = [](VkCommandBuffer) {};
    }
    ~Watch() { VULKAN_HPP_DEFAULT_DISPATCHER = old_; }

  private:
    vk::detail::DispatchLoaderDynamic old_ = VULKAN_HPP_DEFAULT_DISPATCHER;
};
}  // namespace

TEST(Graph, NamesEveryPassForDebuggers) {
    ASSERT_TRUE(Gpu::i().debugUtils());
    GraphCache cache;
    const auto image = makeImage("Image", {1, 1});
    const Watch watch;
    runGraph(cache, [&](Graph& g) {
        g.graphics("Clear").color(g.import(*image), Clear{});
        g.graphics("Part", 12).color(g.import(*image), Keep{}).run([](Pass&) {});
    });
    EXPECT_EQ(seen_.labels, (std::vector<std::string>{"Clear", "Part 12"}));
}

TEST(Graph, DrawsIntoTheWholeTarget) {
    GraphCache cache;
    const Watch watch;
    runGraph(cache, [](Graph& g) {
        const auto chain = g.image("Chain", {.format = Fmt::RGBA8, .extent = {32, 8}, .mips = 3});
        g.graphics("Draw").color(chain.mip(2), Clear{}).keep();
    });
    EXPECT_EQ(seen_.areas, std::vector(2, vk::Rect2D{.extent = {8, 2}}));
    EXPECT_EQ(seen_.viewports, std::vector(1, vk::Viewport{.width = 8, .height = 2, .maxDepth = 1}));
}

TEST(Graph, TheDriverGetsTheBarriersOfThePlan) {
    GraphCache cache;
    const auto screen = makeImage("Screen", {32, 32});
    const Watch watch;
    runGraph(cache, [&](Graph& g) {
        const auto chain = g.image("Chain", {.format = Fmt::RGBA8, .extent = {32, 32}, .mips = 3, .layers = 2});
        const auto depth = g.image("Depth", {.format = Fmt::D32F, .extent = {32, 32}});
        const auto numbers = g.buffer("Numbers", 64);
        const auto nothing = [](Pass&) {};
        g.compute("Fill").write(chain).write(numbers).run(nothing);
        g.graphics("Ground").depth(depth, Clear{}).sample(chain.mip(2).layer(1)).read(numbers).color(g.import(*screen), Clear{});
        g.graphics("Glass").depthRead(depth).color(g.import(*screen), Keep{}).run([](Pass&) {});
    });
    const auto& plan = cache.plan_;
    ASSERT_EQ(seen_.memory.size() + seen_.images.size(), plan.barriers_.size());
    ASSERT_EQ(seen_.memory.size(), 2U);
    usize memory = 0;
    usize image = 0;
    for (const auto& barrier : plan.barriers_) {
        const auto same_scopes = [&](const auto& seen) {
            return seen.srcStageMask == as<VkPipelineStageFlags2>(barrier.src.stages) && seen.srcAccessMask == as<VkAccessFlags2>(barrier.src.access) &&
                   seen.dstStageMask == as<VkPipelineStageFlags2>(barrier.dst.stages) && seen.dstAccessMask == as<VkAccessFlags2>(barrier.dst.access);
        };
        if (barrier.slot == NO_INDEX) {
            EXPECT_TRUE(same_scopes(seen_.memory[memory++]));
            continue;
        }
        const auto& seen = seen_.images[image++];
        EXPECT_TRUE(same_scopes(seen));
        const auto& real = *cache.real_[barrier.slot].image;
        EXPECT_EQ(seen.image, as<VkImage>(real.vk()));
        EXPECT_EQ(seen.oldLayout, as<VkImageLayout>(barrier.from));
        EXPECT_EQ(seen.newLayout, as<VkImageLayout>(barrier.to));
        EXPECT_EQ(seen.subresourceRange.aspectMask, as<VkImageAspectFlags>(fmtInfo(real.format()).aspect));
        EXPECT_EQ(seen.subresourceRange.baseMipLevel, barrier.range.mip);
        EXPECT_EQ(seen.subresourceRange.levelCount, barrier.range.mips);
        EXPECT_EQ(seen.subresourceRange.baseArrayLayer, barrier.range.layer);
        EXPECT_EQ(seen.subresourceRange.layerCount, barrier.range.layers);
        EXPECT_EQ(seen.srcQueueFamilyIndex, VK_QUEUE_FAMILY_IGNORED);
        EXPECT_EQ(seen.dstQueueFamilyIndex, VK_QUEUE_FAMILY_IGNORED);
    }
}

TEST(Graph, LoadsAndStoresOnlyWhatIsNeeded) {
    GraphCache cache;
    const auto screen = makeImage("Screen", {32, 32});
    const Watch watch;
    runGraph(cache, [&](Graph& g) {
        const auto window = g.import(*screen);
        const auto depth = g.image("Depth", {.format = Fmt::D32F, .extent = {32, 32}});
        const auto overdraw = g.image("Overdraw", {.format = Fmt::RGBA8, .extent = {32, 32}});
        g.graphics("Ground").color(window, Clear{RED}).depth(depth, Clear{vec4f{0.5F}});
        g.graphics("Glass").color(window, Keep{}).color(overdraw, Discard{}).depthRead(depth).run([](Pass&) {});
        g.graphics("Roofs").color(window, Keep{}).depth(depth, Keep{}).run([](Pass&) {});
    });
    const auto expect = [](const VkRenderingAttachmentInfo& target, VkImageLayout layout, VkAttachmentLoadOp load, VkAttachmentStoreOp store) {
        EXPECT_EQ(target.imageLayout, layout);
        EXPECT_EQ(target.loadOp, load);
        EXPECT_EQ(target.storeOp, store);
    };
    constexpr auto DRAW = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    ASSERT_EQ(seen_.colors.size(), 4U);
    expect(seen_.colors[0], DRAW, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE);
    EXPECT_EQ(seen_.colors[0].clearValue.color.float32[0], 1.0F);
    expect(seen_.colors[1], DRAW, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE);
    expect(seen_.colors[2], DRAW, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE);
    ASSERT_EQ(seen_.depths.size(), 3U);
    expect(seen_.depths[0], DRAW, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE);
    EXPECT_EQ(seen_.depths[0].clearValue.depthStencil.depth, 0.5F);
    expect(seen_.depths[1], VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_NONE);
    expect(seen_.depths[2], DRAW, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_DONT_CARE);
}

TEST(Graph, DumpsTheNextFrame) {
    GraphCache cache;
    const auto image = makeImage("Screen", {640, 480});
    const auto declare = [&](Graph& g) {
        const auto scene = g.image("Scene", {.format = Fmt::RGBA16F, .extent = {640, 480}, .mips = 2});
        const auto again = g.image("Again", {.format = Fmt::RGBA16F, .extent = {640, 480}, .mips = 2});
        g.graphics("Draw", 3).color(scene.mip(1), Clear{});
        g.copy("Look").from(scene.mip(1)).keep().run([](Pass&) {});
        g.graphics("Later").color(again.mip(1), Clear{}).keep();
        g.compute("Nobody").write(g.buffer("Numbers", 64));
        g.graphics("Screen").color(g.import(*image), Discard{}).run([](Pass&) {});
    };
    ASSERT_EQ(Console::i().run("graph.dump"), Result::OK);
    runGraph(cache, declare);
    const auto lines = Logger::i().recentLines(1);
    ASSERT_FALSE(lines.empty());
    const auto& text = lines.back();
    for (const auto* part : {
             "4 of 5 passes run",
             "Scene                    RGBA16F 640x480, 2 mips, 1 layers, 2.9 MB, from Draw 3 to Look",
             "Again                    RGBA16F 640x480, 2 mips, 1 layers, 2.9 MB, from Later to Later, in the place of Scene",
             "Screen                   RGBA8 640x480, 1 mips, 1 layers, 1.2 MB, from Screen to Screen, stays",
             "Numbers                  64 B, not used",
             "Nobody, does not run",
             "    color Scene mip 1, clear, store",
             "    barrier for Scene mip 1, AttachmentOptimal to TransferSrcOptimal: { ColorAttachmentOutput } { ColorAttachmentWrite } ->",
             "-> { AllTransfer } { TransferRead }",
         }) {
        EXPECT_TRUE(text.contains(part)) << part << "\nis not in\n" << text;
    }
    runGraph(cache, declare);
    EXPECT_EQ(Logger::i().recentLines(1), lines) << "only one frame";
}
