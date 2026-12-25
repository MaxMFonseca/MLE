#include "Readback.h"

#include <stb_image_write.h>

#include <algorithm>
#include <utility>

#include "Gpu.h"
#include "mle/core/Logger.h"
#include "mle/utils/File.h"

namespace mle {
namespace {
using Stage = vk::PipelineStageFlagBits2;
using Access = vk::AccessFlagBits2;

// There can be a lot of work before it. When the card hangs, the driver says that it is lost.
constexpr auto PATIENCE = 1h;

/// Runs copy(cmd, buffer) between everything before and the CPU that reads the buffer.
template <typename F>
Expected<Bytes> copyBack(const std::string& name, u64 size, F&& copy) {
    auto& gpu = Gpu::i();
    const auto uploads_r = gpu.waitUploads(PATIENCE);
    if (!uploads_r) {
        return std::unexpected(uploads_r.error());
    }
    auto buffer_r = gpu.create(BufferCI{.name = "Readback." + name, .size = size, .readback = true});
    if (!buffer_r) {
        return std::unexpected(buffer_r.error());
    }
    const auto& buffer = **buffer_r;

    const vk::MemoryBarrier2 to_cpu{
        .srcStageMask = Stage::eCopy,
        .srcAccessMask = Access::eTransferWrite,
        .dstStageMask = Stage::eHost | Stage::eAllCommands,  // The next frame may write to what is copied here.
        .dstAccessMask = Access::eHostRead,
    };
    const auto cmd = gpu.queue().begin("Readback");
    std::forward<F>(copy)(cmd, buffer.vk());
    cmd.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &to_cpu});
    const auto point_r = gpu.queue().submit({.cmds = {&cmd, 1}, .after = {&*uploads_r, 1}});
    if (!point_r) {
        return std::unexpected(point_r.error());
    }
    if (const auto res = gpu.wait(*point_r, PATIENCE); isError(res)) {
        return std::unexpected(res);
    }
    Bytes ret{buffer.data(), buffer.data() + size};
    Buffer::destroyNow(std::move(*buffer_r));  // Without frames it would stay.
    return ret;
}
}  // namespace

Expected<Bytes> readback(const Buffer& buffer, u64 offset, u64 size) {
    if (offset >= buffer.size() || size > buffer.size() - offset) {
        MLE_E("Buffer '{}' with {} bytes has no {} bytes at {}.", buffer.name(), buffer.size(), std::max<u64>(size, 1), offset);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    size = size == 0 ? buffer.size() - offset : size;
    return copyBack(buffer.name(), size, [&](vk::CommandBuffer cmd, vk::Buffer to) {
        const vk::MemoryBarrier2 barrier{
            .srcStageMask = Stage::eAllCommands,
            .srcAccessMask = Access::eMemoryWrite,
            .dstStageMask = Stage::eCopy,
            .dstAccessMask = Access::eTransferRead,
        };
        const vk::BufferCopy2 region{.srcOffset = offset, .size = size};
        cmd.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &barrier});
        cmd.copyBuffer2({.srcBuffer = buffer.vk(), .dstBuffer = to, .regionCount = 1, .pRegions = &region});
    });
}

Expected<Bytes> readback(const Image& image, u32 mip, u32 layer, vk::ImageLayout layout) {
    if (mip >= image.mips() || layer >= image.layers()) {
        MLE_E("Image '{}' with {} mips and {} layers has no mip {} in layer {}.", image.name(), image.mips(), image.layers(), mip, layer);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    const auto aspect = fmtInfo(image.format()).aspect;
    const vec2u extent = image.extent(mip);
    return copyBack(image.name(), imageBytes(image.format(), extent), [&](vk::CommandBuffer cmd, vk::Buffer to) {
        vk::ImageMemoryBarrier2 barrier{
            .srcStageMask = Stage::eAllCommands,
            .srcAccessMask = Access::eMemoryWrite,
            .dstStageMask = Stage::eCopy,
            .dstAccessMask = Access::eTransferRead,
            .oldLayout = layout,
            .newLayout = vk::ImageLayout::eTransferSrcOptimal,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image = image.vk(),
            .subresourceRange = {aspect, mip, 1, layer, 1},
        };
        const vk::BufferImageCopy2 region{.imageSubresource = {aspect, mip, layer, 1}, .imageExtent = {extent.x, extent.y, 1}};
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
        cmd.copyImageToBuffer2({
            .srcImage = image.vk(),
            .srcImageLayout = vk::ImageLayout::eTransferSrcOptimal,
            .dstBuffer = to,
            .regionCount = 1,
            .pRegions = &region,
        });
        barrier.srcStageMask = Stage::eCopy;
        barrier.srcAccessMask = Access::eNone;
        barrier.dstStageMask = Stage::eAllCommands;
        barrier.dstAccessMask = Access::eMemoryRead | Access::eMemoryWrite;
        std::swap(barrier.oldLayout, barrier.newLayout);
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    });
}

Result savePng(const Path& path, Fmt format, vec2u extent, Bytes pixels) {
    const bool bgra = format == Fmt::BGRA8 || format == Fmt::BGRA8_SRGB;
    if (!bgra && format != Fmt::R8 && format != Fmt::RGBA8 && format != Fmt::RGBA8_SRGB) {
        MLE_E("{} cannot have pixels in {}, only in R8, RGBA8 or BGRA8.", path, format);
        return Result::UNSUPPORTED;
    }
    if (const u64 bytes = imageBytes(format, extent); bytes == 0 || pixels.size() != bytes) {
        MLE_E("{} with {}x{} pixels {} needs {} bytes, not {}.", path, extent.x, extent.y, format, bytes, pixels.size());
        return Result::INVALID_ARGUMENT;
    }
    if (bgra) {
        for (usize i = 0; i < pixels.size(); i += 4) {
            std::swap(pixels[i], pixels[i + 2]);
        }
    }

    Bytes file;
    const auto write = [](void* to, void* data, int size) {
        const auto* bytes = static_cast<const u8*>(data);
        static_cast<Bytes*>(to)->insert(static_cast<Bytes*>(to)->end(), bytes, bytes + size);
    };
    const int channels = as<int>(fmtInfo(format).block_bytes);
    if (stbi_write_png_to_func(write, &file, as<int>(extent.x), as<int>(extent.y), channels, pixels.data(), 0) == 0) {
        MLE_E("{} with {}x{} pixels cannot be written.", path, extent.x, extent.y);
        return Result::ALLOCATION_FAILED;
    }
    return writeFileAtomic(path, file);
}

Result savePng(const Path& path, const Image& image, vk::ImageLayout layout) {
    auto pixels_r = readback(image, 0, 0, layout);
    return pixels_r ? savePng(path, image.format(), image.extent(), std::move(*pixels_r)) : pixels_r.error();
}
}  // namespace mle
