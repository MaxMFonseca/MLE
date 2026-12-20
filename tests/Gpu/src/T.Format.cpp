#include "GpuTest.h"

TEST(Format, CompressedImagesHaveWholeBlocks) {
    EXPECT_EQ(imageBytes(Fmt::BC4, {1, 1}), 8U);
    EXPECT_EQ(imageBytes(Fmt::BC7, {4, 4}), 16U);
    EXPECT_EQ(imageBytes(Fmt::BC7, {5, 4}), 32U);
    EXPECT_EQ(imageBytes(Fmt::BC5, {13, 7}), 4U * 2U * 16U);
    // 13x7, 6x3, 3x1, 1x1
    EXPECT_EQ(imageBytes(Fmt::BC4, {13, 7}, 4), (8U + 2U + 1U + 1U) * 8U);
    EXPECT_EQ(imageBytes(Fmt::BC4, {13, 7}, 4, 6), (8U + 2U + 1U + 1U) * 8U * 6U);
}

TEST(Format, SizesOfPlainImages) {
    EXPECT_EQ(imageBytes(Fmt::RGBA8, {13, 7}), 13U * 7U * 4U);
    EXPECT_EQ(imageBytes(Fmt::RGBA16F, {13, 7}, 2, 3), ((13U * 7U) + (6U * 3U)) * 8U * 3U);
    EXPECT_EQ(imageBytes(Fmt::RGBA32F, {65536, 65536}), u64{64} << 30U);
}

TEST(Format, MipsGoDownToOnePixel) {
    EXPECT_EQ(mipCount({1, 1}), 1U);
    EXPECT_EQ(mipCount({256, 1}), 9U);
    EXPECT_EQ(mipCount({13, 7}), 4U);
    EXPECT_EQ(mipExtent({13, 7}, 3), vec2u(1, 1));
}

// With odd sizes, all mips and several layers
TEST(Format, PixelsOfEveryFormatComeBack) {
    for (usize i = 1; i < FMT_COUNT; ++i) {
        const auto format = as<Fmt>(i);
        const ImageCI ci{.name = std::string{enumName(format)}, .format = format, .extent = {37, 22}, .mips = mipCount({37, 22}), .layers = 3};
        const auto pixels = testPixels(i, ci);
        expectPixels(*unwrap(Gpu::i().upload(ci, pixels)), pixels);
    }
}
