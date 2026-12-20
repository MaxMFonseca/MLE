#include <algorithm>
#include <array>
#include <latch>
#include <semaphore>
#include <set>
#include <thread>
#include <vector>

#include "GpuTest.h"
#include "World.h"
#include "mle/utils/containers/Mailbox.h"

namespace {
constexpr vec4f MAGENTA{1, 0, 1, 1};
constexpr vec4f BLACK{0, 0, 0, 1};

Probe look(TexId image, u32 how, vec4f at, u32 smp = NEAREST_CLAMP, f32 mip = 0) {
    return {.image = image, .how = how, .smp = smp, .mip = mip, .at = at};
}

ImageHnd depthImage(const std::string& name, vec2u extent, const std::vector<f32>& pixels, u32 layers = 1) {
    auto ret = unwrap(Gpu::i().upload(ImageCI{.name = name, .format = Fmt::D32F, .extent = extent, .layers = layers}, toBytes(pixels)));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([](GpuFrame&) {});
    return ret;
}

/// How each kind of image is read, at a pixel of the missing picture that is magenta and at one that is black.
const std::vector<std::pair<Probe, vec4f>>& missingPictures() {
    constexpr vec4f FIRST{0.5F / 8, 0.5F / 8, 0, 0};
    constexpr vec4f SECOND{1.5F / 8, 0.5F / 8, 0, 0};
    static const std::vector<std::pair<Probe, vec4f>> ALL = {
        {look(0, READ_2D, FIRST), MAGENTA},
        {look(0, READ_2D, SECOND), BLACK},
        {look(0, READ_2D_ARRAY, FIRST), MAGENTA},
        {look(0, READ_2D_ARRAY, SECOND), BLACK},
        {look(0, READ_CUBE, {1, 1 - (2 * FIRST.x), 1 - (2 * FIRST.y), 0}), MAGENTA},
        {look(0, READ_CUBE, {1, 1 - (2 * SECOND.y), 1 - (2 * SECOND.x), 0}), BLACK},
        {look(0, READ_PIXEL, {0, 0, 0, 0}), MAGENTA},
        {look(0, READ_PIXEL, {1, 0, 0, 0}), BLACK},
        {look(0, READ_PIXEL_UINT, {0, 0, 0, 0}), vec4f{as<f32>(0xFFFF00FF), 0, 0, 1}},
        {look(0, READ_PIXEL_UINT, {1, 0, 0, 0}), vec4f{as<f32>(0xFF000000), 0, 0, 1}},
        {look(0, READ_SHADOW, {FIRST.x, FIRST.y, 0.5F, 0}), vec4f{0}},
        {look(0, READ_SHADOW, {SECOND.x, SECOND.y, 0.5F, 0}), vec4f{1}},
        {look(0, READ_SHADOW_ARRAY, {FIRST.x, FIRST.y, 0, 0.5F}), vec4f{0}},
        {look(0, READ_SHADOW_ARRAY, {SECOND.x, SECOND.y, 0, 0.5F}), vec4f{1}},
    };
    return ALL;
}

void expectSeen(const std::vector<std::pair<Probe, vec4f>>& expected) {
    std::vector<Probe> probes;
    std::ranges::transform(expected, std::back_inserter(probes), &std::pair<Probe, vec4f>::first);
    const auto seen = probe(probes);
    for (usize i = 0; i < expected.size(); ++i) {
        const auto difference = glm::abs(seen[i] - expected[i].second);
        EXPECT_LT(std::max({difference.x, difference.y, difference.z, difference.w}), 0.01F)
            << i << ": " << fmt::format("{} is not {}, how {}, at {}", seen[i], expected[i].second, probes[i].how, probes[i].at);
    }
}
}  // namespace

TEST(Heap, EveryKindOfImageAndEveryPart) {
    const auto flat = halfImage({.name = "Flat", .extent = {8, 4}, .mips = 3});
    const auto array = halfImage({.name = "Array", .extent = {4, 4}, .mips = 2, .layers = 3});
    const auto cube = halfImage({.name = "Cube", .extent = {2, 2}, .mips = 2, .layers = 6, .cube = true});
    const auto depth = depthImage("Depth", {2, 1}, {0.25F, 0.75F});
    const auto integers =
        unwrap(Gpu::i().upload(ImageCI{.name = "Integers", .format = Fmt::RG16_UINT, .extent = {2, 1}}, toBytes(std::vector<u16>{1, 2, 60'000, 4})));
    ASSERT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([](GpuFrame&) {});

    // The middle of pixel 5, 2 in the first mip, then of 2, 1 in the second one and 1, 0 in the third
    std::vector<std::pair<Probe, vec4f>> expected = {
        {look(flat->tex(), READ_2D, {5.5F / 8, 2.5F / 4, 0, 0}), {5, 2, 0, 0}},
        {look(flat->tex(), READ_2D_MIP, {2.5F / 4, 1.5F / 2, 0, 0}, NEAREST_CLAMP, 1), {2, 1, 1, 0}},
        {look(flat->tex(), READ_PIXEL, {1, 0, 0, 0}, NEAREST_CLAMP, 2), {1, 0, 2, 0}},
        {look(flat->tex({.mip = 1, .mips = 1}), READ_2D, {2.5F / 4, 1.5F / 2, 0, 0}), {2, 1, 1, 0}},
        {look(flat->tex({.mip = 1}), READ_2D_MIP, {1.5F / 2, 0.5F, 0, 0}, NEAREST_CLAMP, 1), {1, 0, 2, 0}},
        {look(array->tex(), READ_2D_ARRAY, {1.5F / 4, 3.5F / 4, 2, 0}), {1, 3, 0, 2}},
        {look(array->tex(), READ_2D_ARRAY, {1.5F / 2, 0.5F / 2, 1, 0}, NEAREST_CLAMP, 1), {1, 0, 1, 1}},
        {look(array->tex({.layer = 1, .layers = 1}), READ_2D, {1.5F / 4, 3.5F / 4, 0, 0}), {1, 3, 0, 1}},
        {look(array->tex({.layer = 2, .layers = 1, .array = true}), READ_2D_ARRAY, {1.5F / 4, 3.5F / 4, 0, 0}), {1, 3, 0, 2}},
        {look(cube->tex({.layer = 4, .layers = 1}), READ_2D, {1.5F / 2, 0.5F / 2, 0, 0}), {1, 0, 0, 4}},
        {look(cube->tex({.array = true}), READ_2D_ARRAY, {1.5F / 2, 0.5F / 2, 5, 0}), {1, 0, 0, 5}},
        {look(depth->tex(), READ_2D, {0.75F, 0.5F, 0, 0}), {0.75F, 0, 0, 1}},
        {look(integers->tex(), READ_PIXEL_UINT, {1, 0, 0, 0}), {60'000, 4, 0, 1}},
    };
    const std::array<vec3f, 6> sides = {{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    for (u32 side = 0; side < sides.size(); ++side) {
        expected.emplace_back(look(cube->tex(), READ_CUBE, {sides.at(side), 0}, NEAREST_CLAMP, 1), vec4f(0, 0, 1, side));
    }
    expectSeen(expected);
}

TEST(Heap, SamplersReadBetweenAndBeyondThePixels) {
    // Two pixels, 0 and 1. Their middles are at 0.25 and 0.75.
    const auto two = halfImage({.name = "Two", .extent = {2, 1}}, [](u32 x, u32, u32, u32) { return vec4f{as<f32>(x)}; });
    const auto mips = halfImage({.name = "Mips", .extent = {16, 16}, .mips = 4}, [](u32, u32, u32 mip, u32) { return vec4f{as<f32>(mip)}; });
    std::vector<std::pair<Probe, vec4f>> expected;
    const auto expect = [&](u32 smp, f32 x, f32 value) { expected.emplace_back(look(two->tex(), READ_2D, {x, 0.5F, 0, 0}, smp), vec4f{value}); };
    for (const u32 smp : {LINEAR_CLAMP, LINEAR_REPEAT, LINEAR_MIRROR, ANISO_REPEAT}) {
        expect(smp, 0.25F, 0);
        expect(smp, 0.5F, 0.5F);
        expect(smp, 0.625F, 0.75F);
    }
    for (const u32 smp : {NEAREST_CLAMP, NEAREST_REPEAT}) {
        expect(smp, 0.49F, 0);
        expect(smp, 0.51F, 1);
    }
    expect(LINEAR_CLAMP, 1.25F, 1);
    expect(LINEAR_CLAMP, -0.25F, 0);
    expect(NEAREST_CLAMP, 1.25F, 1);
    expect(LINEAR_REPEAT, 1.25F, 0);
    expect(LINEAR_REPEAT, 1, 0.5F);
    expect(NEAREST_REPEAT, 1.25F, 0);
    expect(ANISO_REPEAT, 1.25F, 0);
    expect(LINEAR_MIRROR, 1.25F, 1);
    expect(LINEAR_MIRROR, 1.75F, 0);
    // Halfway between two mips
    expected.emplace_back(look(mips->tex(), READ_2D_MIP, {0.5F, 0.5F, 0, 0}, LINEAR_CLAMP, 1.5F), vec4f{1.5F});
    expected.emplace_back(look(mips->tex(), READ_2D_MIP, {0.5F, 0.5F, 0, 0}, NEAREST_CLAMP, 1.6F), vec4f{2});
    // Each pixel of the screen is as large as 4 or 8 of the image.
    expected.emplace_back(look(mips->tex(), READ_2D_CHANGE, {0.5F, 0.5F, 0, 0}, LINEAR_CLAMP, 4.0F / 16), vec4f{2});
    expected.emplace_back(look(mips->tex({.array = true}), READ_2D_ARRAY_CHANGE, {0.5F, 0.5F, 0, 0}, LINEAR_CLAMP, 8.0F / 16), vec4f{3});
    // With a function of GLSL itself. The order of the four pixels is from there too.
    expected.emplace_back(look(two->tex(), READ_GATHER, {0.5F, 0.5F, 0, 0}, LINEAR_CLAMP), vec4f{0, 1, 1, 0});
    expectSeen(expected);
}

TEST(Heap, ShadowsKnowThatOneIsNear) {
    const auto wall = depthImage("Wall", {2, 1}, {0.5F, 0});
    const auto cascades = depthImage("Cascades", {1, 1}, {0.5F, 0.25F}, 2);
    expectSeen({
        {look(wall->tex(), READ_SHADOW, {0.25F, 0.5F, 0.6F, 0}), vec4f{1}},  // In front of the wall
        {look(wall->tex(), READ_SHADOW, {0.25F, 0.5F, 0.5F, 0}), vec4f{1}},  // The wall itself
        {look(wall->tex(), READ_SHADOW, {0.25F, 0.5F, 0.4F, 0}), vec4f{0}},  // Behind it
        {look(wall->tex(), READ_SHADOW, {0.75F, 0.5F, 0.4F, 0}), vec4f{1}},  // Next to it
        {look(wall->tex(), READ_SHADOW, {0.5F, 0.5F, 0.4F, 0}), vec4f{0.5F}},
        {look(wall->tex(), READ_SHADOW, {-1.5F, 0.5F, 0.01F, 0}), vec4f{1}},  // Beyond the edge of the image
        {look(cascades->tex(), READ_SHADOW_ARRAY, {0.5F, 0.5F, 0, 0.3F}), vec4f{0}},
        {look(cascades->tex(), READ_SHADOW_ARRAY, {0.5F, 0.5F, 1, 0.3F}), vec4f{1}},
    });
}

// Format.h says which ones shaders can write. Reading needs the format in the shader.
TEST(Heap, StorageImagesOfEveryFormat) {
    const auto pipeline = Pipelines::i().add<FormatsPC>(ComputeCI{.name = "Formats", .shader = "shaders/formats.comp"});
    const auto seen = unwrap(Gpu::i().create(BufferCI{.name = "Seen", .size = 2 * sizeof(vec4f)}));
    for (usize i = 1; i < FMT_COUNT; ++i) {
        const auto format = as<Fmt>(i);
        const auto& info = fmtInfo(format);
        if (info.block_size > 1 || info.srgb || format == Fmt::BGRA8 || format == Fmt::D32F) {
            continue;
        }
        const auto image =
            unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = format, .extent = {2, 2}, .mips = 2, .layers = 2, .use = ImageUseFlagBits::STORAGE}));
        constexpr u32 ADDED = 100;
        runFrame([&](GpuFrame& frame) {
            transition(frame.cmd(), *image, vk::ImageLayout::eUndefined, vk::ImageLayout::eGeneral);
            Commands cmd{frame.cmd()};
            cmd.bind(
                pipeline,
                {.seen = seen->address(), .image = image->img(0, 1), .format = as<u32>(i), .todo = info.integer ? WRITE_INTEGERS : WRITE_FLOATS, .pad = 0});
            cmd.dispatch({1, 1, 1});
            barrier(frame.cmd());
            if (format == Fmt::R32_UINT) {
                cmd.push(FormatsPC{.seen = seen->address(), .image = image->img(0, 1), .format = as<u32>(i), .todo = ADD_ONE, .pad = 0});
                cmd.dispatch({ADDED / 2, 1, 1});
                barrier(frame.cmd());
            }
            cmd.push(FormatsPC{.seen = seen->address(), .image = image->img(0, 1), .format = as<u32>(i), .todo = READ_BACK, .pad = 0});
            cmd.dispatch({1, 1, 1});
        });
        const auto name = enumName(format);
        const i32 channels = name.contains("RGBA") || name.contains("A2") ? 4 : (name.contains("B10F") ? 3 : (name.contains("RG") ? 2 : 1));
        const f32 one = info.integer ? 60'000.0F : 1.0F;
        std::array<vec4f, 2> expected{vec4f{one, 0, one, 0}, vec4f{format == Fmt::R32_UINT ? ADDED : 0, one, 0, one}};
        for (auto& pixel : expected) {
            for (i32 channel = channels; channel < 4; ++channel) {
                pixel[channel] = channel == 3 ? 1.0F : 0.0F;
            }
        }
        EXPECT_EQ(readValues<vec4f>(*seen), std::vector(expected.begin(), expected.end())) << name;
    }
}

TEST(Heap, NumberZeroIsAPictureOfEveryKind) {
    expectSeen(missingPictures());
    // Whatever is written into number 0 is gone.
    const auto numbers = unwrap(Gpu::i().create(BufferCI{.name = "Numbers", .size = 1000}));
    const auto pipeline = Pipelines::i().add<EverythingPC>(ComputeCI{.name = "Everything", .shader = "shaders/everything.comp"});
    runFrame([&](GpuFrame& frame) {
        Commands cmd{frame.cmd()};
        cmd.view(Weather{.turn = mat4f{1}, .wind = {5, 5, 5}, .speed = 1, .slower = 1, .pad = 0});
        cmd.bind(pipeline, {.numbers = numbers->address(), .sums = numbers->address(), .from = 0, .to = 0});
        cmd.dispatch({3, 3, 1});
    });
    // Integers have an image of their own for that. Only the GPU-assisted checks of the validation layer see whether it fits, and only in frames
    // with a single dispatch.
    const auto formats = Pipelines::i().add<FormatsPC>(ComputeCI{.name = "Formats", .shader = "shaders/formats.comp"});
    for (const u32 todo : {WRITE_FLOATS, WRITE_INTEGERS, ADD_ONE}) {
        runFrame([&](GpuFrame& frame) {
            Commands cmd{frame.cmd()};
            cmd.bind(formats, {.seen = numbers->address(), .image = 0, .format = 0, .todo = todo, .pad = 0});
            cmd.dispatch({1, 1, 1});
        });
    }
    expectSeen(missingPictures());
}

// Like a chain of mips that is not there yet
TEST(Heap, NumberZeroHasEveryMip) {
    expectSeen({
        {look(0, READ_PIXEL, {0, 0, 0, 0}, NEAREST_CLAMP, 3), MAGENTA},
        {look(0, READ_PIXEL_UINT, {0, 0, 0, 0}, NEAREST_CLAMP, 3), vec4f{as<f32>(0xFFFF00FF), 0, 0, 1}},
    });
}

// Otherwise a driver may write behind the end of the picture.
TEST(Heap, NumberZeroHasRoomForTheLargestPixels) {
    const auto seen = unwrap(Gpu::i().create(BufferCI{.name = "Seen", .size = 2 * sizeof(vec4f)}));
    const auto formats = Pipelines::i().add<FormatsPC>(ComputeCI{.name = "Formats", .shader = "shaders/formats.comp"});
    for (const u32 todo : {WRITE_LARGE, READ_BACK}) {
        runFrame([&](GpuFrame& frame) {
            Commands cmd{frame.cmd()};
            cmd.bind(formats, {.seen = seen->address(), .image = 0, .format = as<u32>(std::to_underlying(Fmt::RGBA32_UINT)), .todo = todo, .pad = 0});
            cmd.dispatch({1, 1, 1});
        });
    }
    EXPECT_EQ(readValues<vec4f>(*seen), std::vector(2, vec4f{1, 2, 3, 4}));
}

TEST(Heap, AnImageHasNoNumberBeforeItIsReady) {
    auto& gpu = Gpu::i();
    check(gpu.beginFrame());
    const auto image = unwrap(gpu.upload(ImageCI{.name = "Late", .format = Fmt::RGBA8, .extent = {4, 4}, .mips = 2}, Bytes(80)));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    EXPECT_EQ(image->tex(), 0U);
    (void)unwrap(gpu.endFrame());
    EXPECT_EQ(image->tex(), 0U);
    runFrame([](GpuFrame&) {});
    const auto number = image->tex();
    EXPECT_NE(number, 0U);
    EXPECT_EQ(image->tex({.mips = 2}), number);
    EXPECT_NE(image->tex({.mip = 1}), number);
}

TEST(Heap, ThreadsGetTheSameNumbers) {
    for (u32 round = 0; round < 20; ++round) {
        const auto image =
            unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = Fmt::RGBA8, .extent = {128, 128}, .mips = 8, .use = ImageUseFlagBits::STORAGE}));
        std::array<std::vector<u32>, 4> numbers;
        std::latch start{numbers.size()};
        {
            std::array<std::jthread, numbers.size()> threads;
            for (auto& mine : numbers) {
                threads.at(&mine - numbers.data()) = std::jthread([&] {
                    start.arrive_and_wait();
                    for (u32 mip = 0; mip < image->mips(); ++mip) {
                        mine.push_back(image->tex({.mip = mip}));
                        mine.push_back(image->img(mip));
                    }
                });
            }
        }
        for (const auto& mine : numbers) {
            EXPECT_EQ(mine, numbers.front());
        }
    }
}

// The end of every game: the images go, and no frame comes after that.
TEST(Heap, AnImageGoesRightBeforeTheGpu) {
    const WithoutGpu stopped;
    const ServiceScope<Gpu> gpu{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
    const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Last", .format = Fmt::RGBA8, .extent = {4, 4}, .use = ImageUseFlagBits::STORAGE}));
    EXPECT_NE(image->tex(), 0U);
    EXPECT_NE(image->img(), 0U);
}

// The frame that is on its way still sees the image, and so does everybody else until that frame is done. Then its place has the picture that
// is there for number 0, of the same kind.
TEST(Heap, TheNumberOfADestroyedImageIsNeverRandomMemory) {
    auto flat = halfImage({.name = "Flat", .extent = {8, 8}}, [](u32, u32, u32, u32) { return vec4f{7}; });
    auto array = halfImage({.name = "Array", .extent = {8, 8}, .layers = 2}, [](u32, u32, u32, u32) { return vec4f{7}; });
    auto cube = halfImage({.name = "Cube", .extent = {8, 8}, .layers = 6, .cube = true}, [](u32, u32, u32, u32) { return vec4f{7}; });
    auto depth = depthImage("Depth", {8, 8}, std::vector(64, 0.25F));
    auto cascades = depthImage("Cascades", {8, 8}, std::vector(128, 0.25F), 2);
    auto integers = unwrap(Gpu::i().create(ImageCI{.name = "Integers", .format = Fmt::R32_UINT, .extent = {8, 8}}));
    const std::array<TexId, 9> numbers = {flat->tex(),  flat->tex(),     array->tex(), cube->tex(),
                                          depth->tex(), cascades->tex(), flat->tex(),  integers->tex()};  // In the order of READ_

    // Not the last frame, but one that waits: the old picture is still there.
    std::vector<Probe> probes{look(flat->tex(), READ_2D, {0.5F, 0.5F, 0, 0}), look(cube->tex(), READ_CUBE, {1, 0, 0, 0})};
    const auto pipeline = Pipelines::i().add<ProbePC>(ComputeCI{.name = "Probe", .shader = "shaders/probe.comp"});
    const auto results = unwrap(Gpu::i().create(BufferCI{.name = "Results", .size = FRAMES_IN_FLIGHT * probes.size() * sizeof(vec4f)}));
    Brake brake;
    const auto stop = brake.wait();
    for (u32 i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        const auto record = [&](GpuFrame& frame) {
            const auto memory = frame.alloc<Probe>(probes.size());
            std::ranges::copy(probes, memory.cpu);
            Commands cmd{frame.cmd()};
            cmd.bind(pipeline,
                     {.probes = memory.gpu, .results = results->address() + (i * probes.size() * sizeof(vec4f)), .first = 0, .count = as<u32>(probes.size())});
            cmd.dispatchPixels({probes.size(), 1});
            flat.reset();
            array.reset();
            cube.reset();
            depth.reset();
            cascades.reset();
            integers.reset();
        };
        runFrame(record, {&stop, 1});
    }
    brake.release();
    EXPECT_EQ(readValues<vec4f>(*results), std::vector(FRAMES_IN_FLIGHT * probes.size(), vec4f{7}));

    runFrames();
    auto expected = missingPictures();
    for (auto& [p, value] : expected) {
        p.image = numbers.at(p.how);
    }
    expectSeen(expected);
}

TEST(Heap, ANumberIsFreeOnlyWhenTheCardIsDone) {
    auto& heap = Gpu::i().heap();
    runFrames();
    // Somebody else has all numbers that are free.
    const auto other = unwrap(Gpu::i().create(ImageCI{.name = "Other", .format = Fmt::RGBA8, .extent = {1, 1}, .use = ImageUseFlagBits::STORAGE}));
    auto image = unwrap(Gpu::i().create(ImageCI{.name = "Image", .format = Fmt::RGBA8, .extent = {1, 1}, .use = ImageUseFlagBits::STORAGE}));
    const auto tex = image->tex();
    const auto img = image->img();
    std::vector<TexId> all_tex;
    std::vector<ImgId> all_img;
    const auto take_all = [&] {
        for (u32 id = heap.add(Heap::Use::READ, other->view()); id != 0; id = heap.add(Heap::Use::READ, other->view())) {
            all_tex.push_back(id);
        }
        for (u32 id = heap.add(Heap::Use::WRITE, other->view()); id != 0; id = heap.add(Heap::Use::WRITE, other->view())) {
            all_img.push_back(id);
        }
    };
    {
        const Log log;
        take_all();
        EXPECT_TRUE(log.text().contains("All 32768 numbers for images that shaders read are taken")) << log.text();
        EXPECT_EQ(other->tex(), 0U) << "It is seen as the missing picture, and nothing crashes.";
        EXPECT_EQ(other->img(), 0U);
    }
    EXPECT_EQ(std::set<TexId>(all_tex.begin(), all_tex.end()).size(), all_tex.size()) << "Nobody shares a number.";
    EXPECT_GT(all_tex.size(), 32'000U);

    {
        Brake brake;
        const auto stop = brake.wait();
        runFrame([&](GpuFrame&) { image.reset(); }, {&stop, 1});
        for (u32 i = 1; i < FRAMES_IN_FLIGHT; ++i) {
            runFrame([&](GpuFrame&) {}, {&stop, 1});
        }
        const usize before = all_tex.size() + all_img.size();
        take_all();
        EXPECT_EQ(all_tex.size() + all_img.size(), before) << "The card can still use them.";
    }
    runFrames();
    take_all();
    EXPECT_EQ(all_tex.back(), tex);
    EXPECT_EQ(all_img.back(), img);
    for (const auto id : all_tex) {
        heap.remove(Heap::Use::READ, id);
    }
    for (const auto id : all_img) {
        heap.remove(Heap::Use::WRITE, id);
    }
    EXPECT_NE(other->tex(), 0U) << "It gets one as soon as there is one.";
}

// Frames read a part of them. There are far fewer numbers than images, so each number is used again many times.
TEST(Heap, TenThousandImagesFromFourThreadsWhileFramesRun) {
    constexpr u32 COUNT = 10'000;
    constexpr u32 THREADS = 4;
    constexpr u32 NUMBERS = 400;
    auto& gpu = Gpu::i();
    auto& heap = gpu.heap();
    const auto pipeline = Pipelines::i().add<ProbePC>(ComputeCI{.name = "Probe", .shader = "shaders/probe.comp"});
    ASSERT_EQ(pipeline.waitReady(), Result::OK);
    runFrames();
    const usize free_before = heap.free_[0].size();
    const auto other = unwrap(gpu.create(ImageCI{.name = "Other", .format = Fmt::RGBA8, .extent = {1, 1}}));
    std::vector<TexId> taken;
    while (heap.free_[0].size() > NUMBERS) {
        taken.push_back(heap.add(Heap::Use::READ, other->view()));
    }

    struct Sample {
        u32 value = 0;
        ImageHnd image;
    };
    Mailbox<Sample> made;
    std::counting_semaphore<> free_numbers{NUMBERS};
    // The number is free when the card is done, in the order of the calls.
    const auto destroy = [&](ImageHnd image) {
        image.reset();
        gpu.retire([&] { free_numbers.release(); });
    };
    std::atomic<u32> running = THREADS;
    std::array<std::jthread, THREADS> threads;
    for (u32 thread = 0; thread < THREADS; ++thread) {
        threads.at(thread) = std::jthread([&, thread] {
            for (u32 i = thread; i < COUNT; i += THREADS) {
                free_numbers.acquire();
                const ImageCI ci{.name = "Image", .format = Fmt::R32_UINT, .extent = {1 + (i % 3), 1}};
                if (i % 3 == 0) {
                    made.send({.value = i, .image = unwrap(gpu.upload(ci, toBytes(std::vector(ci.extent.x, i))))});
                } else {
                    auto image = unwrap(gpu.create(ci));
                    EXPECT_NE(image->tex(), 0U);
                    destroy(std::move(image));
                }
            }
            --running;
        });
    }

    const auto results = unwrap(gpu.upload(BufferCI{.name = "Results"}, Bytes(COUNT * sizeof(vec4f))));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    std::vector<Sample> samples;
    std::vector<Sample> fresh;
    u32 seen = 0;
    while (running > 0 || !made.empty() || !samples.empty()) {
        made.take(fresh);
        std::ranges::move(fresh, std::back_inserter(samples));
        runFrame([&](GpuFrame& frame) {
            const auto waiting = std::ranges::partition(samples, [](const Sample& sample) { return sample.image->ready(); });
            const usize count = samples.size() - waiting.size();
            Commands cmd{frame.cmd()};
            for (usize i = 0; i < count; ++i) {
                const auto memory = frame.alloc<Probe>();
                *memory.cpu = look(samples[i].image->tex(), READ_PIXEL_UINT, {});
                cmd.bind(pipeline, {.probes = memory.gpu, .results = results->address() + (samples[i].value * sizeof(vec4f)), .first = 0, .count = 1});
                cmd.dispatch({1, 1, 1});
                destroy(std::move(samples[i].image));
                ++seen;
            }
            samples.erase(samples.begin(), samples.begin() + as<isize>(count));
        });
    }
    const auto values = readValues<vec4f>(*results);
    for (u32 i = 0; i < COUNT; i += 3) {
        ASSERT_EQ(values[i], vec4f(i, 0, 0, 1)) << i;
    }
    EXPECT_EQ(seen, (COUNT + 2) / 3);
    runFrames();
    for (const auto id : taken) {
        heap.remove(Heap::Use::READ, id);
    }
    EXPECT_EQ(heap.free_[0].size(), free_before);
}
