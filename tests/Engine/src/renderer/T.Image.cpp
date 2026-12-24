
#include <gtest/gtest.h>

#include <cstddef>
#include <filesystem>
#include <fstream>

#include <stb_image_write.h>

#include "mle/core/Consts.h"
#include "mle/core/Paths.h"
#include "mle/renderer/Buffer.h"
#include "mle/renderer/CommandManager.h"
#include "mle/renderer/Image.h"
#include "mle/renderer/Renderer.h"
#include "mle/renderer/Types.h"

using namespace mle;  // NOLINT

namespace {
constexpr std::array<std::string_view, 6> CUBEMAP_FACE_NAMES{"px", "nx", "py", "ny", "pz", "nz"};

class TemporaryCubemapFolder {
  public:
    TemporaryCubemapFolder(u32 width = 8, u32 height = 8) {
        const auto* test_info = testing::UnitTest::GetInstance()->current_test_info();
        path_ = std::filesystem::temp_directory_path() / (std::string{"mle_"} + test_info->test_suite_name() + "_" + test_info->name());
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
        for (const std::string_view face : CUBEMAP_FACE_NAMES) {
            writeFace(face, width, height);
        }
    }

    ~TemporaryCubemapFolder() { std::filesystem::remove_all(path_); }

    MLE_NO_COPY_MOVE(TemporaryCubemapFolder)

    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

    void writeFace(std::string_view face, u32 width, u32 height, u8 value = 255) const {
        const std::vector<u8> pixels(as<usize>(width) * height * 4, value);
        const auto file = path_ / (std::string{face} + ".png");
        const auto file_name = file.string();
        ASSERT_EQ(stbi_write_png(file_name.c_str(), as<int>(width), as<int>(height), 4, pixels.data(), as<int>(width * 4)), 1);
    }

  private:
    std::filesystem::path path_;
};
}  // namespace

TEST(Image, CubemapFolderLoadsFacesInOrder) {
    const TemporaryCubemapFolder folder;
    for (usize i = 0; i < CUBEMAP_FACE_NAMES.size(); ++i) {
        folder.writeFace(CUBEMAP_FACE_NAMES.at(i), 8, 8, as<u8>(i * 40));
    }

    const auto cubemap = Image::readCubemapFolder(folder.path().string());
    ASSERT_TRUE(cubemap.has_value());
    for (usize i = 0; i < CUBEMAP_FACE_NAMES.size(); ++i) {
        EXPECT_EQ(cubemap->at(i).pixels.at(0), as<u8>(i * 40));
    }

    const auto image = Image::createCubemapHnd(*cubemap);
    EXPECT_EQ(image->getLayerCount(), 6);
    EXPECT_EQ(image->getDefaultViewType(), vk::ImageViewType::eCube);
}

TEST(Image, CubemapFolderRejectsUnsupportedDesiredChannels) {
    const auto cubemap = Image::readCubemapFolder("unused", 3);
    ASSERT_FALSE(cubemap.has_value());
    EXPECT_EQ(cubemap.error(), Result::INVALID_ARGUMENT);
}

TEST(Image, CubemapFolderRejectsRectangularFaces) {
    const TemporaryCubemapFolder folder{8, 4};
    const auto cubemap = Image::readCubemapFolder(folder.path().string());
    ASSERT_FALSE(cubemap.has_value());
    EXPECT_EQ(cubemap.error(), Result::INVALID_ARGUMENT);
}

TEST(Image, CubemapFolderRejectsCorruptPng) {
    const TemporaryCubemapFolder folder;
    std::ofstream{folder.path() / "nz.png", std::ios::binary | std::ios::trunc} << "not a png";

    const auto cubemap = Image::readCubemapFolder(folder.path().string());
    ASSERT_FALSE(cubemap.has_value());
    EXPECT_EQ(cubemap.error(), Result::INVALID_ARGUMENT);
}

TEST(Image, CubemapFolderRejectsExtraFile) {
    const TemporaryCubemapFolder folder;
    std::ofstream{folder.path() / "extra.png", std::ios::binary} << "extra";

    const auto cubemap = Image::readCubemapFolder(folder.path().string());
    ASSERT_FALSE(cubemap.has_value());
    EXPECT_EQ(cubemap.error(), Result::INVALID_ARGUMENT);
}

TEST(Image, ObjectIdFormatIsR32UintColorAttachment) {
    const auto format = VkCtx::getFormat("object_id");
    ASSERT_TRUE(format.has_value());
    EXPECT_EQ(*format, ImageFormat::OBJECT_ID);
    EXPECT_EQ(Renderer::i().vk().getVkImageFormat(*format), vk::Format::eR32Uint);

    const auto usage = Renderer::i().vk().getVkImageUsage(*format);
    EXPECT_EQ(usage & vk::ImageUsageFlagBits::eColorAttachment, vk::ImageUsageFlagBits::eColorAttachment);
    EXPECT_EQ(usage & vk::ImageUsageFlagBits::eSampled, vk::ImageUsageFlagBits::eSampled);
    EXPECT_EQ(usage & vk::ImageUsageFlagBits::eTransferSrc, vk::ImageUsageFlagBits::eTransferSrc);
    EXPECT_EQ(usage & vk::ImageUsageFlagBits::eTransferDst, vk::ImageUsageFlagBits::eTransferDst);
}

TEST(Image, ReleaseThenAcquireOnSameQueue) {
    Image::CI ci{};
    ci.extent = {4, 4};
    ci.format = ImageFormat::TEXTURE_4U;
    ci.extra_usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst;
    auto img = Image::createHnd(ci);

    Image::RawData first;
    first.extent = {4, 4};
    first.channels = 4;
    first.pixels.resize(4UL * 4 * 4, 0x11);
    Image::RawData second = first;
    std::ranges::fill(second.pixels, 0x22);

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    auto first_staging = img->copyRaw(cmd, first);
    img->ownershipRelease(cmd, cmd.queueDataIdx());
    img->ownershipAcquire(cmd);
    EXPECT_EQ(img->queue_data_idx_, cmd.queueDataIdx());
    EXPECT_EQ(img->layout_, vk::ImageLayout::eTransferDstOptimal);
    // The state is unchanged, so the acquire is the only thing ordering these two writes.
    auto second_staging = img->copyRaw(cmd, second);
    cmd_mgr.submitOTSWait(std::move(cmd));

    auto readback = img->copyToBufferOTS();
    const std::span<u8> mapped_span(static_cast<u8*>(readback->map()), second.pixels.size());
    EXPECT_TRUE(std::ranges::equal(mapped_span, second.pixels));
}

TEST(Image, OwnershipTransferKeepsLayoutAndContents) {
    Image::CI ci{};
    ci.extent = {4, 4};
    ci.format = ImageFormat::TEXTURE_4U;
    ci.extra_usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst;
    auto img = Image::createHnd(ci);

    Image::RawData raw;
    raw.extent = {4, 4};
    raw.channels = 4;
    raw.pixels.resize(4UL * 4 * 4);
    for (usize i = 0; i < raw.pixels.size(); ++i) {
        raw.pixels[i] = as<u8>(i);
    }

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    auto staging = img->copyRaw(cmd, raw);
    cmd_mgr.submitOTSWait(std::move(cmd));

    for (const auto type : {GCmdType::GRAPHICS, GCmdType::COMPUTE, GCmdType::TRANSFER}) {
        const auto layout = img->getLayout();
        img->ownershipReleaseOTSAcquireOTSWait(type);
        EXPECT_EQ(img->queue_data_idx_, cmd_mgr.queueDataIdx(type));
        EXPECT_EQ(img->getLayout(), layout);

        auto readback = img->copyToBufferOTS();
        const std::span<u8> mapped_span(static_cast<u8*>(readback->map()), raw.pixels.size());
        EXPECT_TRUE(std::ranges::equal(mapped_span, raw.pixels));
    }
}

TEST(Image, CopyImage) {
    Image::CI ci_src{};
    ci_src.extent = {8, 8};
    ci_src.format = ImageFormat::TEXTURE_4U;
    ci_src.extra_usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst;
    auto src_img = Image::createHnd(ci_src);

    Image::CI ci_dst = ci_src;
    auto dst_img = Image::createHnd(ci_dst);

    Image::RawData raw;
    raw.extent = {8, 8};
    raw.channels = 4;
    raw.pixels.resize(8UL * 8 * 4);
    for (usize i = 0; i < raw.pixels.size(); ++i) {
        raw.pixels[i] = as<u8>(i);
    }

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    auto staging = src_img->copyRaw(cmd, raw);
    dst_img->copyImage(cmd, *src_img);
    cmd_mgr.submitOTSWait(std::move(cmd));

    auto readback = dst_img->copyToBufferOTS();
    u8* mapped = static_cast<u8*>(readback->map());
    std::span<u8> mapped_span(mapped, raw.pixels.size());
    EXPECT_TRUE(std::ranges::equal(mapped_span, raw.pixels));
}

TEST(Image, BlitImage) {
    Image::CI ci_src{};
    ci_src.extent = {8, 8};
    ci_src.format = ImageFormat::TEXTURE_4U;
    ci_src.extra_usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst;
    auto src_img = Image::createHnd(ci_src);

    Image::CI ci_dst = ci_src;
    ci_dst.extent = {4, 4};
    auto dst_img = Image::createHnd(ci_dst);

    Image::RawData raw;
    raw.extent = {8, 8};
    raw.channels = 4;
    raw.pixels.resize(8UL * 8 * 4);
    for (usize i = 0; i < raw.pixels.size(); ++i) {
        // Blocks of 2x2 equal pixels, so halving the size gives exact values with any filter.
        const usize x = i / 4 % 8;
        const usize y = i / 32;
        raw.pixels[i] = as<u8>((((y / 2 * 4) + (x / 2)) * 10) + (i % 4));
    }

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::GRAPHICS);
    auto staging = src_img->copyRaw(cmd, raw);

    Recti src_rect{{0, 0}, {8, 8}};
    Recti dst_rect{{0, 0}, {4, 4}};
    dst_img->blitImage(cmd, *src_img, src_rect, dst_rect);
    cmd_mgr.submitOTSWait(std::move(cmd));

    auto readback = dst_img->copyToBufferOTS();
    u8* mapped = as<u8*>(readback->map());
    std::span<u8> mapped_span(mapped, as<usize>(dst_img->getExtent().x * dst_img->getExtent().y * dst_img->getChannelCount()));
    for (usize i = 0; i < mapped_span.size(); ++i) {
        ASSERT_EQ(mapped_span[i], (i / 4 * 10) + (i % 4));
    }
}

namespace {
void loadAndCompareTest120Aux(Image::RawData& loaded) {
    Image::CI ci{};
    ci.extent = loaded.extent;
    ci.format = ImageFormat::TEXTURE_4U;
    ci.extra_usage = vk::ImageUsageFlagBits::eTransferDst;
    auto img = Image::createHnd(ci);

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    auto staging = img->copyRaw(cmd, loaded);
    cmd_mgr.submitOTSWait(std::move(cmd));

    auto readback = img->copyToBufferOTS();
    u8* mapped = as<u8*>(readback->map());
    std::span<u8> mapped_span(mapped, loaded.pixels.size());

    EXPECT_EQ(loaded.pixels.size(), mapped_span.size());
    EXPECT_TRUE(std::ranges::equal(mapped_span, loaded.pixels));

    EXPECT_EQ(mapped_span[(0 * 4) + 0], 0);
    EXPECT_EQ(mapped_span[(0 * 4) + 1], 120);
    EXPECT_EQ(mapped_span[(0 * 4) + 2], 240);
    EXPECT_EQ(mapped_span[(0 * 4) + 3], 255);

    EXPECT_EQ(mapped_span[(15 * 4) + 0], 0);
    EXPECT_EQ(mapped_span[(150 * 4) + 1], 120);
    EXPECT_EQ(mapped_span[(300 * 4) + 2], 240);
    EXPECT_EQ(mapped_span[(315 * 4) + 3], 255);
}
}  // namespace

TEST(Image, LoadAndCompare120) {
    auto loaded = Image::readFile(Paths::i().res() / "textures/i/test120.png");
    EXPECT_TRUE(loaded.has_value());
    if (!loaded.has_value()) {
        return;
    }
    loadAndCompareTest120Aux(loaded.value());
}

TEST(Image, LoadAndCompare120c3c) {
    auto loaded = Image::readFile(Paths::i().res() / "textures/i/test120c3c.png", 4);
    EXPECT_TRUE(loaded.has_value());
    if (!loaded.has_value()) {
        return;
    }
    loadAndCompareTest120Aux(loaded.value());
}

TEST(Image, SaveToPng) {
    Image::CI ci{};
    ci.extent = {100, 100};
    ci.format = ImageFormat::COLOR;
    ci.extra_usage = vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst;
    auto image = Image::createHnd(ci);

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::GRAPHICS);
    image->clear(cmd, Color::RED);
    cmd_mgr.submitOTSWait(std::move(cmd));

    const std::string path = "test_image_save.png";
    if (std::filesystem::exists(path)) {
        std::filesystem::remove(path);
    }

    image->saveToPng(path);

    const auto saved = Image::readFile(path);
    std::filesystem::remove(path);
    ASSERT_TRUE(saved.has_value());
    EXPECT_EQ(saved->extent, vec2u(100, 100));
    EXPECT_EQ(std::vector<int>(saved->pixels.begin(), saved->pixels.begin() + 4), (std::vector<int>{255, 0, 0, 255}));
}
