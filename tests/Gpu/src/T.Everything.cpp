#include <vector>

#include "GpuTest.h"

// Images by number, buffers by address, the data of a view and push constants, in one shader. Compared with the same work on the CPU.
TEST(Everything, AShaderGetsAllOfItAtOnce) {
    constexpr vec2u SIZE{13, 7};
    constexpr usize PIXELS = usize{SIZE.x} * SIZE.y;
    auto& gpu = Gpu::i();
    std::vector<vec4f> colors;
    std::vector<u32> numbers{1'000'000};
    for (u32 i = 0; i < PIXELS; ++i) {
        colors.emplace_back(i, i * 2, 0.5F, 1);
        numbers.push_back((i * i) + 7);
    }
    const auto from = unwrap(gpu.upload(ImageCI{.name = "From", .format = Fmt::RGBA32F, .extent = SIZE}, toBytes(colors)));
    const auto to = unwrap(gpu.create(ImageCI{.name = "To", .format = Fmt::RGBA32F, .extent = SIZE, .use = ImageUseFlagBits::STORAGE}));
    const auto numbers_buffer = unwrap(gpu.upload(BufferCI{.name = "Numbers"}, toBytes(numbers)));
    const auto sums_buffer = unwrap(gpu.create(BufferCI{.name = "Sums", .size = PIXELS * sizeof(u32)}));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());

    const auto pipeline = Pipelines::i().add<EverythingPC>(ComputeCI{.name = "Everything", .shader = "shaders/everything.comp"});
    // Another view before it, which must not be the one that is used.
    const Weather wrong{.turn = mat4f{0}, .wind = {9, 9, 9}, .speed = 9, .slower = 9, .pad = 0};
    const Weather weather{.turn = mat4f{{0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 2, 0}, {0, 0, 0, 1}}, .wind = {1, 2, 3}, .speed = 1000, .slower = 200, .pad = 0};
    runFrame([&](GpuFrame& frame) {
        transition(frame.cmd(), *to, vk::ImageLayout::eUndefined, vk::ImageLayout::eGeneral);
        Commands cmd{frame.cmd()};
        cmd.view(wrong);
        cmd.view(weather);
        cmd.bind(pipeline, {.numbers = numbers_buffer->address(), .sums = sums_buffer->address(), .from = from->tex(), .to = to->img()});
        cmd.dispatchPixels(SIZE);
        transition(frame.cmd(), *to, vk::ImageLayout::eGeneral, Image::UPLOADED);
    });

    std::vector<vec4f> expected_colors;
    std::vector<u32> expected_sums;
    for (usize i = 0; i < PIXELS; ++i) {
        expected_colors.push_back((weather.turn * colors[i]) + vec4f{weather.wind * 5.0F, 0});
        expected_sums.push_back(numbers[i] + numbers[i + 1]);
    }
    expectPixels(*to, toBytes(expected_colors));
    expectBytes(*sums_buffer, toBytes(expected_sums));
}

// Like bloom: each mip of each layer has a number for reading and one for writing.
TEST(Everything, EveryMipIsMadeFromTheOneBeforeIt) {
    const auto image = halfImage({.name = "Bloom", .extent = {16, 8}, .mips = 4, .layers = 2, .use = ImageUseFlagBits::STORAGE});
    const auto pipeline = Pipelines::i().add<HalfPC>(ComputeCI{.name = "Half", .shader = "shaders/half.comp"});
    runFrame([&](GpuFrame& frame) {
        Commands cmd{frame.cmd()};
        for (u32 mip = 1; mip < image->mips(); ++mip) {
            transition(cmd.vk(), *image, Image::UPLOADED, vk::ImageLayout::eGeneral, mip);
            for (u32 layer = 0; layer < image->layers(); ++layer) {
                const auto from = image->tex({.mip = mip - 1, .mips = 1, .layer = layer, .layers = 1});
                cmd.bind(pipeline, {.from = from, .to = image->img(mip, layer), .size = vec2f{image->extent(mip)}});
                cmd.dispatchPixels(image->extent(mip));
            }
            transition(cmd.vk(), *image, vk::ImageLayout::eGeneral, Image::UPLOADED, mip);
        }
    });

    for (u32 mip = 1; mip < image->mips(); ++mip) {
        for (u32 layer = 0; layer < image->layers(); ++layer) {
            // Where the pixels of the first mip are that belong to one of these, on average
            const vec2u extent = image->extent(mip);
            std::vector<vec4f> expected(usize{extent.x} * extent.y);
            for (usize i = 0; i < expected.size(); ++i) {
                expected[i] = {((vec2f(i % extent.x, i / extent.x) + 0.5F) * as<f32>(1U << mip)) - 0.5F, 0, layer};
            }
            EXPECT_EQ(readHalves(*image, mip, layer), expected) << "Mip " << mip << ", layer " << layer;
        }
    }
}

TEST(Everything, BothSidesSeeTheSameBytes) {
    auto& gpu = Gpu::i();
    const auto numbers = unwrap(gpu.upload(BufferCI{.name = "Numbers"}, toBytes(std::vector<u32>{1, 2, 3000})));
    const Every every{
        .u8s = {200, 201, 202},
        .one_u8 = 203,
        .a_u16 = 60'000,
        .b_u16 = 60'001,
        .a_u32 = 4'000'000,
        .a_i32 = -5,
        .a_f32 = 6.5F,
        .a_vec2f = {7.25F, 8.5F},
        .a_vec3f = {9, 10, 11},
        .a_vec4f = {12, 13, 14, 15},
        .a_vec2i = {-16, 17},
        .a_vec3i = {-18, 19, -20},
        .a_vec4i = {21, -22, 23, -24},
        .a_vec2u = {25, 26},
        .a_vec3u = {27, 28, 29},
        .a_vec4u = {30, 31, 32, 33},
        .a_mat3f = {{34, 35, 36}, {37, 38, 39}, {40, 41, 42}},
        .a_mat4f = {{43, 44, 45, 46}, {47, 48, 49, 50}, {51, 52, 53, 54}, {55, 56, 57, 58}},
        .a_tex = 59,
        .an_img = 60,
        .inner = {{.a = {61, 62, 63}, .b = 64}, {.a = {65, 66, 67}, .b = 68}},
        .floats = {69, 70, 71},
        .an_address = numbers->address(),
        .last = 72,
        .pad = 0,
    };
    const std::vector<vec4f> expected = {
        {200, 201, 202, 203},   {60'000, 60'001, 4'000'000, -5},
        {6.5F, 7.25F, 8.5F, 0}, {9, 10, 11, 0},
        {12, 13, 14, 15},       {-16, 17, 0, 0},
        {-18, 19, -20, 0},      {21, -22, 23, -24},
        {25, 26, 0, 0},         {27, 28, 29, 0},
        {30, 31, 32, 33},       {34, 35, 36, 0},
        {37, 38, 39, 0},        {40, 41, 42, 0},
        {43, 44, 45, 46},       {47, 48, 49, 50},
        {51, 52, 53, 54},       {55, 56, 57, 58},
        {59, 60, 0, 0},         {61, 62, 63, 64},
        {65, 66, 67, 68},       {69, 70, 71, 72},
        {3000, 0, 0, 0},
    };
    const auto values = unwrap(gpu.create(BufferCI{.name = "Values", .size = expected.size() * sizeof(vec4f)}));
    const auto pipeline = Pipelines::i().add<EveryPC>(ComputeCI{.name = "Types", .shader = "shaders/types.comp"});
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    runFrame([&](GpuFrame& frame) {
        const auto all = frame.alloc<Every>(2);
        all.cpu[0] = Every{};
        all.cpu[1] = every;
        Commands cmd{frame.cmd()};
        cmd.bind(pipeline, {.all = all.gpu, .values = values->address()});
        cmd.dispatch({1, 1, 1});
    });
    const auto seen = readValues<vec4f>(*values);
    for (usize i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(seen[i], expected[i]) << i << ": " << fmt::format("{} is not {}", seen[i], expected[i]);
    }
}
