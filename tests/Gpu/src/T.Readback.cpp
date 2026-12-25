#include <stb_image.h>

#include "GpuTest.h"
#include "mle/gpu/Readback.h"
#include "mle/utils/File.h"

TEST(Readback, PartsOfABuffer) {
    const auto bytes = testBytes(1, 1000);
    const auto buffer = unwrap(Gpu::i().upload(BufferCI{.name = "Buffer"}, toBytes(bytes)));
    EXPECT_TRUE(same(unwrap(readback(*buffer, 100)), bytes.subspan(100)));
    EXPECT_TRUE(same(unwrap(readback(*buffer, 999, 1)), bytes.subspan(999)));
    EXPECT_FALSE(readback(*buffer, 1000).has_value());
    EXPECT_FALSE(readback(*buffer, 999, 2).has_value());
    EXPECT_FALSE(readback(*buffer, 1, max<u64>()).has_value());
}

TEST(Readback, NeedsNoFramesToGiveItsMemoryBack) {
    auto& gpu = Gpu::i();
    const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Buffer"}, Bytes(1000)));
    ASSERT_TRUE(gpu.waitUploads(FOREVER).has_value());
    const u64 before = gpu.memory().used;
    (void)unwrap(readback(*buffer));
    EXPECT_EQ(gpu.memory().used, before);
}

TEST(Readback, ImagesInAnotherLayoutStayInIt) {
    const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Target", .format = Fmt::RGBA8, .extent = {5, 3}, .use = ImageUseFlagBits::TARGET}));
    runFrame([&](GpuFrame& frame) { clear(frame.cmd(), *image); });
    for (u32 i = 0; i < 2; ++i) {
        EXPECT_TRUE(same(unwrap(readback(*image, 0, 0, vk::ImageLayout::eColorAttachmentOptimal)), Bytes(60, 0)));
    }
    EXPECT_FALSE(readback(*image, 1).has_value());
    EXPECT_FALSE(readback(*image, 0, 1).has_value());
}

TEST(Readback, PngFilesHaveTheRightColors) {
    const TempDir dir;
    const Bytes rgba = {255, 0, 0, 255, 0, 255, 0, 128, 0, 0, 255, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};  // 3x2
    auto bgra = rgba;
    for (usize i = 0; i < bgra.size(); i += 4) {
        std::swap(bgra[i], bgra[i + 2]);
    }
    for (const auto format : {Fmt::RGBA8, Fmt::RGBA8_SRGB, Fmt::BGRA8, Fmt::BGRA8_SRGB}) {
        const bool swapped = format == Fmt::BGRA8 || format == Fmt::BGRA8_SRGB;
        const auto image = unwrap(Gpu::i().upload(ImageCI{.name = "Colors", .format = format, .extent = {3, 2}}, swapped ? bgra : rgba));
        const auto path = dir / fmt::format("{}.png", format);
        ASSERT_EQ(savePng(path, *image), Result::OK);
        const auto file = unwrap(readFileBytes(path));
        ASSERT_EQ(savePng(path, format, {3, 2}, swapped ? bgra : rgba), Result::OK);
        EXPECT_EQ(unwrap(readFileBytes(path)), file);

        vec2i size;
        int channels = 0;
        auto* pixels = stbi_load_from_memory(file.data(), as<int>(file.size()), &size.x, &size.y, &channels, 0);
        ASSERT_NE(pixels, nullptr);
        EXPECT_EQ(size, vec2i(3, 2));
        ASSERT_EQ(channels, 4);
        EXPECT_TRUE(same({pixels, rgba.size()}, rgba)) << enumName(format);
        stbi_image_free(pixels);
    }
}

TEST(Readback, RefusesWhatCannotBeAPng) {
    const TempDir dir;
    const auto path = dir / "wrong.png";
    EXPECT_EQ(savePng(path, Fmt::RGBA16F, {1, 1}, Bytes(8)), Result::UNSUPPORTED);
    EXPECT_EQ(savePng(path, Fmt::RGBA8, {3, 2}, Bytes(23)), Result::INVALID_ARGUMENT);
    EXPECT_EQ(savePng(path, Fmt::RGBA8, {0, 2}, {}), Result::INVALID_ARGUMENT);
    EXPECT_FALSE(std::filesystem::exists(path));
}
