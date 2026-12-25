#include <algorithm>
#include <string>
#include <vector>

#include "GpuTest.h"

namespace {
ComputePipeline<ConstantsPC> counter() {
    return Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Constants", .shader = "shaders/constants.comp"});
}
GraphicsPipeline<CornersPC> corners() {
    return Pipelines::i().add<CornersPC>(
        GraphicsCI{.name = "Corners", .vert = "shaders/corners.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA16F}, .blend = Blend::ADDITIVE});
}
/// Which pixels are not black
std::string drawn(const Canvas& canvas) {
    std::string ret;
    for (const auto& pixel : canvas.pixels()) {
        ret += pixel.x > 0 ? '#' : '.';
    }
    return ret;
}
}  // namespace

// The memory of the frame is almost full, so there is a new buffer in the middle of this.
TEST(Commands, EveryDispatchSeesTheViewBeforeIt) {
    constexpr u32 COUNT = 60;
    struct Large {
        Weather weather{};
        std::array<u8, Heap::MAX_VIEW_BYTES - sizeof(Weather)> rest{};
    };
    const auto pipeline = Pipelines::i().add<EverythingPC>(ComputeCI{.name = "Everything", .shader = "shaders/everything.comp"});
    const auto numbers = unwrap(Gpu::i().create(BufferCI{.name = "Numbers", .size = 1000}));
    std::vector<ImageHnd> images;
    runFrame([&](GpuFrame& frame) {
        (void)frame.alloc<u8>();
        (void)frame.alloc<u8>(frame.memory_->size() - frame.used_ - (10 * Heap::MAX_VIEW_BYTES));
        const auto* first = frame.memory_.get();
        Commands cmd{frame.cmd()};
        for (u32 i = 0; i < COUNT; ++i) {
            const auto& image = *images.emplace_back(
                unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = Fmt::RGBA32F, .extent = {1, 1}, .use = ImageUseFlagBits::STORAGE})));
            transition(frame.cmd(), image, vk::ImageLayout::eUndefined, vk::ImageLayout::eGeneral);
            const Weather weather{.turn = mat4f{0}, .wind = vec3f(i, 1, 2), .speed = 1, .slower = 1, .pad = 0};
            if (i % 3 == 0) {
                cmd.view(Large{.weather = weather});
            } else {
                cmd.view(weather);
            }
            cmd.bind(pipeline, {.numbers = numbers->address(), .sums = numbers->address(), .from = 0, .to = image.img()});
            cmd.dispatch({1, 1, 1});
            transition(frame.cmd(), image, vk::ImageLayout::eGeneral, Image::UPLOADED);
        }
        EXPECT_NE(frame.memory_.get(), first);
    });
    for (u32 i = 0; i < COUNT; ++i) {
        expectPixels(*images[i], toBytes(std::vector{vec4f(i, 1, 2, 0)}));
    }
}

TEST(Commands, IndirectDispatch) {
    const auto values = unwrap(Gpu::i().upload(BufferCI{.name = "Values"}, Bytes(sizeof(vec4f))));
    const auto groups = unwrap(Gpu::i().upload(BufferCI{.name = "Groups"}, Bytes(2 * sizeof(u32))));
    ASSERT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([&](GpuFrame& frame) {
        (void)frame.alloc<u32>();  // So the offset is not 0.
        const auto size = frame.alloc<vk::DispatchIndirectCommand>();
        *size.cpu = {.x = 2, .y = 3, .z = 4};
        Commands cmd{frame.cmd()};
        cmd.bind(counter(), {.values = values->address(), .groups = groups->address()});
        cmd.dispatchIndirect(size.buffer, size.offset);
    });
    EXPECT_EQ(readValues<u32>(*groups).front(), 24U);
}

// Each way to draw covers one more pixel.
TEST(Commands, EveryWayToDraw) {
    const Canvas canvas{{8, 1}};
    canvas.draw([](Commands& cmd) {
        auto& frame = Gpu::i().frame();
        // A quad on every pixel, with the number of the pixel as color. Its corners are 0 to 5, 6 to 11 and so on.
        const auto memory = frame.alloc<Corner>(48);
        for (usize i = 0; i < 8; ++i) {
            const f32 left = (as<f32>(i) / 4) - 1;
            std::ranges::copy(quad({left, -1}, {left + 0.25F, 1}, vec4f{as<f32>(i + 1)}), memory.cpu + (i * 6));
        }
        cmd.bind(corners(), {.corners = memory.gpu});
        cmd.draw(6);
        cmd.draw(6, 1, 6);
        cmd.draw(6, 2, 12);

        const auto wide = frame.alloc<u32>(12);
        const auto narrow = frame.alloc<u16>(12);
        for (u32 i = 0; i < 12; ++i) {
            wide.cpu[i] = i;
            narrow.cpu[i] = as<u16>(i);
        }
        cmd.indices(wide.buffer, wide.offset);
        cmd.drawIndexed(6, 1, 6, 12);  // Index 6 and 12 more: the fourth quad
        cmd.indices(narrow.buffer, narrow.offset, vk::IndexType::eUint16);
        cmd.drawIndexed(6, 1, 0, 24);

        const auto indirect = frame.alloc<vk::DrawIndirectCommand>(2);
        indirect.cpu[0] = {.vertexCount = 6, .instanceCount = 1, .firstVertex = 30};
        indirect.cpu[1] = {.vertexCount = 6, .instanceCount = 1, .firstVertex = 36};
        cmd.drawIndirect(indirect.buffer, indirect.offset, 2);
        const auto indexed = frame.alloc<vk::DrawIndexedIndirectCommand>(1);
        *indexed.cpu = {.indexCount = 6, .instanceCount = 1, .vertexOffset = 42};
        cmd.drawIndexedIndirect(indexed.buffer, indexed.offset, 1);
    });
    std::vector<f32> seen;
    std::ranges::transform(canvas.pixels(), std::back_inserter(seen), &vec4f::x);
    EXPECT_EQ(seen, (std::vector<f32>{1, 2, 6, 4, 5, 6, 7, 8}));
}

TEST(Commands, ViewportAndScissor) {
    const Canvas canvas{{4, 4}};
    canvas.draw([](Commands& cmd) {
        const auto memory = Gpu::i().frame().alloc<Corner>(6);
        std::ranges::copy(quad({-1, -1}, {1, 1}, vec4f{1}), memory.cpu);
        cmd.beginLabel("Two parts");
        cmd.bind(corners(), {.corners = memory.gpu});
        cmd.viewport({1, 0, 2, 2});
        cmd.draw(6);
        cmd.viewport({0, 0, 4, 4});
        cmd.scissor({3, 1, 1, 3});
        cmd.draw(6);
        cmd.endLabel();
    });
    EXPECT_EQ(drawn(canvas), ".##..###...#...#");

    // Like a list that is scrolled out of the window
    canvas.draw([](Commands& cmd) {
        const auto memory = Gpu::i().frame().alloc<Corner>(6);
        std::ranges::copy(quad({-1, -1}, {1, 1}, vec4f{1}), memory.cpu);
        cmd.bind(corners(), {.corners = memory.gpu});
        cmd.scissor({-2, -1, 4, 3});
        cmd.draw(6);
        cmd.scissor({-9, 3, 4, 3});
        cmd.draw(6);
    });
    EXPECT_EQ(drawn(canvas), "##..##..........");
}

TEST(Commands, CopiesOfPartsAndOfWholeMips) {
    auto& gpu = Gpu::i();
    const ImageCI ci{.name = "Image", .format = Fmt::RG8, .extent = {8, 6}, .mips = 2, .layers = 2};
    const auto pixels = testPixels(1, ci);
    const auto from = unwrap(gpu.upload(ci, pixels));
    const auto to = unwrap(gpu.upload(ci, Bytes(pixels.size())));
    const auto buffer = unwrap(gpu.create(BufferCI{.name = "Buffer", .size = 1000}));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    runFrame([&](GpuFrame& frame) {
        Commands cmd{frame.cmd()};
        transition(cmd.vk(), *from, Image::UPLOADED, vk::ImageLayout::eTransferSrcOptimal);
        transition(cmd.vk(), *to, Image::UPLOADED, vk::ImageLayout::eTransferDstOptimal);
        cmd.copy(*from, {.mip = 1, .layer = 1}, *to, {.mip = 1, .layer = 0});                        // A whole mip
        cmd.copy(*from, {.offset = {2, 1}, .extent = {3, 2}}, *to, {.layer = 1, .offset = {5, 4}});  // Its lower right corner
        cmd.copy(*from, {}, *to, {.layer = 1, .offset = {1, 0}, .extent = {2, 1}});                  // Only the target says how much.
        cmd.copy(*from, {.mip = 1}, buffer->vk(), 100);
        barrier(cmd.vk());
        cmd.copy(buffer->vk(), 100, buffer->vk(), 200, 24);
        barrier(cmd.vk());
        cmd.copy(buffer->vk(), 200, *to, {.mip = 1, .layer = 1});
        const auto four = frame.alloc<u16>(4);
        std::ranges::copy(std::vector<u16>{1, 2, 3, 4}, four.cpu);
        cmd.copy(four.buffer, four.offset, *to, {.offset = {0, 2}, .extent = {2, 2}});
        transition(cmd.vk(), *to, vk::ImageLayout::eTransferDstOptimal, Image::UPLOADED);
    });

    const auto pixel = [&](Bytes& image, u32 mip, u32 layer, u32 x, u32 y) -> u16& {
        const vec2u extent = mipExtent(ci.extent, mip);
        return rAs<u16*>(image.data() + (mip == 0 ? 0 : imageBytes(ci.format, ci.extent, 1, 2)))[(((layer * extent.y) + y) * extent.x) + x];
    };
    auto source = pixels;
    Bytes expected(pixels.size());
    for (u32 y = 0; y < 3; ++y) {
        for (u32 x = 0; x < 4; ++x) {
            pixel(expected, 1, 0, x, y) = pixel(source, 1, 1, x, y);
            pixel(expected, 1, 1, x, y) = pixel(source, 1, 0, x, y);
            if (x < 3 && y < 2) {
                pixel(expected, 0, 1, 5 + x, 4 + y) = pixel(source, 0, 0, 2 + x, 1 + y);
            }
            if (x < 2 && y < 1) {
                pixel(expected, 0, 1, 1 + x, y) = pixel(source, 0, 0, x, y);
            }
            if (x < 2 && y < 2) {
                pixel(expected, 0, 0, x, 2 + y) = as<u16>(1 + x + (2 * y));
            }
        }
    }
    expectPixels(*to, expected);
}

TEST(CommandsDeathTest, WhatDoesNotFitToThePipelineIsAMistake) {
    if (!IS_DEBUG_BUILD) {
        GTEST_SKIP() << "Only builds with asserts look.";
    }
    const auto expect = [](void (*record)(Commands&), std::string_view text) {
        const auto frame = [record] {
            runFrame([record](GpuFrame& frame) {
                Commands cmd{frame.cmd()};
                record(cmd);
            });
        };
        expectCrash(frame, text);
    };
    expect([](Commands& cmd) { cmd.draw(3); }, "bind() is missing");
    const auto forget = [](Commands& cmd) {
        cmd.bind(counter());
        cmd.dispatch({1, 1, 1});
    };
    expect(forget, "pipeline 'Constants' needs push constants: push() with mle::ConstantsPC is missing");
    const auto push = [](Commands& cmd) {
        cmd.bind(counter());
        cmd.push(CornersPC{});
    };
    expect(push, "pipeline 'Constants' has mle::ConstantsPC for push constants, not mle::CornersPC");
    const auto draw = [](Commands& cmd) {
        cmd.bind(counter());
        cmd.draw(3);
    };
    expect(draw, "pipeline 'Constants' is for computing");
    const auto copy = [](Commands& cmd) {
        const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = Fmt::R8, .extent = {8, 8}}));
        cmd.copy(*image, {.extent = {4, 4}}, *image, {.extent = {2, 2}});
    };
    expect(copy, "both parts of a copy need the same extent");
    const auto beyond = [](Commands& cmd) {
        const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = Fmt::R8, .extent = {8, 8}}));
        cmd.copy(*image, {.offset = {4, 4}}, Gpu::i().frame().alloc<u8>(64).buffer, 0);
    };
    expect(beyond, "a part with an offset needs an extent");
}
