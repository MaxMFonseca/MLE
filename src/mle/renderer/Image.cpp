#include "Image.h"

#include <stb_image.h>
#include <stb_image_write.h>

#include <array>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <vulkan/vulkan_enums.hpp>
#include <vulkan/vulkan_structs.hpp>

#include "Buffer.h"
#include "Utils.h"
#include "VkCtx.h"
#include "mle/core/Consts.h"
#include "mle/core/Logger.h"
#include "mle/renderer/Renderer.h"
#include "vulkan/vulkan.hpp"

namespace mle {
namespace {
static constexpr std::array<std::string_view, 6> CUBEMAP_FACE_NAMES{
    "px", "nx", "py", "ny", "pz", "nz",
};

[[maybe_unused]] std::pair<std::mutex&, std::vector<Image*>&> getAliveObjects() {
    static std::vector<Image*> alloc_info;
    static std::mutex mutex;
    return {mutex, alloc_info};
}

void addAliveObject(Image* self) {
    if constexpr (IS_DEBUG_BUILD) {
        auto [m, v] = getAliveObjects();
        std::scoped_lock lock(m);
        v.emplace_back(self);
    }
}

void removeAliveObject(Image* self) {
    if constexpr (IS_DEBUG_BUILD) {
        auto [m, v] = getAliveObjects();
        std::scoped_lock lock(m);
        std::erase(v, self);
    }
}
}  // namespace

ImageHnd Image::createHnd(const CI& ci) {
    auto img = std::make_unique<Image>();
    img->init(ci);
    return img;
}

Image::~Image() {
    if (!o_) {
        return;
    }
    for (auto v : views_) {
        Renderer::i().destroy(v);
    }
    if (allocation_) {
        vmaDestroyImage(Renderer::i().vk().getVma(), o_, allocation_);
        removeAliveObject(this);
    }
}

Image::Image(Image&& other) noexcept :
    o_(other.o_),
    vk_format_(other.vk_format_),
    format_(other.format_),
    usage_(other.usage_),
    queue_data_idx_(other.queue_data_idx_),
    extent_(other.extent_),
    array_layers_(other.array_layers_),
    default_view_type_(other.default_view_type_),
    allocation_(other.allocation_),
    allocation_info_(other.allocation_info_),
    state_(other.state_),
    views_(std::move(other.views_)) {
    other.o_ = nullptr;
    other.allocation_ = {};
    other.allocation_info_ = {};
    other.views_.clear();
}

Image& Image::operator=(Image&& other) noexcept {
    if (this != &other) {
        o_ = other.o_;
        vk_format_ = other.vk_format_;
        format_ = other.format_;
        usage_ = other.usage_;
        queue_data_idx_ = other.queue_data_idx_;
        extent_ = other.extent_;
        array_layers_ = other.array_layers_;
        default_view_type_ = other.default_view_type_;
        allocation_ = other.allocation_;
        allocation_info_ = other.allocation_info_;
        state_ = other.state_;
        views_ = std::move(other.views_);
        other.o_ = nullptr;
        other.allocation_ = {};
        other.allocation_info_ = {};
        other.views_.clear();
    }
    return *this;
}

void Image::init(const CI& ci) {
    extent_ = ci.extent;
    format_ = ci.format;
    array_layers_ = ci.array_layers;
    default_view_type_ = ci.view_type;

    if (ci.format != Format::SWAPCHAIN) {
        vk_format_ = Renderer::i().vk().getVkImageFormat(ci.format);
        usage_ = Renderer::i().vk().getVkImageUsage(ci.format);
    } else {
        vk_format_ = Renderer::i().frameRenderer().getSwapchainFormat();
        usage_ = Renderer::i().frameRenderer().getSwapchianImageUsage();
    }

    usage_ |= ci.extra_usage;

    if (!ci.non_owned_image) {
        vk::ImageCreateInfo image_ci{};
        image_ci.flags = ci.create_flags;
        image_ci.imageType = vk::ImageType::e2D;
        image_ci.format = vk_format_;
        image_ci.extent.width = extent_.x;
        image_ci.extent.height = extent_.y;
        image_ci.extent.depth = 1;
        image_ci.mipLevels = 1;
        image_ci.arrayLayers = array_layers_;
        image_ci.samples = vk::SampleCountFlagBits::e1;
        image_ci.tiling = vk::ImageTiling::eOptimal;
        image_ci.usage = usage_;
        image_ci.initialLayout = vk::ImageLayout::eUndefined;
        image_ci.sharingMode = vk::SharingMode::eExclusive;

        VmaAllocationCreateInfo alloc_ci{};
        alloc_ci.usage = VMA_MEMORY_USAGE_GPU_ONLY;
        alloc_ci.priority = 1.0F;

        VkImage vk_image = VK_NULL_HANDLE;

        const auto& raw_image_ci = static_cast<const VkImageCreateInfo&>(image_ci);
        auto create_result =
            vmaCreateImage(Renderer::i().vk().getVma(), &raw_image_ci, &alloc_ci, &vk_image, &allocation_, &allocation_info_);
        addAliveObject(this);
        check(create_result);
        o_ = vk_image;

        auto _ = createView();
    } else {
        o_ = ci.non_owned_image;
        auto _ = createView();
    }
}

vk::ImageView Image::createView(const ViewCI& ci) {
    vk::ImageViewCreateInfo image_view_ci{};
    image_view_ci.image = o_;
    image_view_ci.viewType = ci.view_type.value_or(default_view_type_);
    image_view_ci.format = vk_format_;
    image_view_ci.components.r = ci.r;
    image_view_ci.components.g = ci.g;
    image_view_ci.components.b = ci.b;
    image_view_ci.components.a = ci.a;
    image_view_ci.subresourceRange.aspectMask =
        (usage_ & vk::ImageUsageFlagBits::eDepthStencilAttachment) ? vk::ImageAspectFlagBits::eDepth : vk::ImageAspectFlagBits::eColor;
    image_view_ci.subresourceRange.baseMipLevel = 0;
    image_view_ci.subresourceRange.levelCount = 1;
    image_view_ci.subresourceRange.baseArrayLayer = 0;
    image_view_ci.subresourceRange.layerCount = array_layers_;

    vk::ImageView vkhnd = unwrap(Renderer::i().vk().getDevice().createImageView(image_view_ci));
    views_.push_back(vkhnd);
    return vkhnd;
}

// TODO: SHOULD I DO THIS AUTO?
void Image::checkQueueOwnership(const CommandBuffer& cmd) {
    if (queue_data_idx_ == NO_QUEUE) {
        queue_data_idx_ = cmd.queueDataIdx();
    }
    MLE_ASSERT_LOG(queue_data_idx_ == cmd.queueDataIdx(), "Queue ownership mismatch, transfer the ownerships! image: {}, cmd: {}", queue_data_idx_,
                   cmd.queueDataIdx());
}

void Image::copyBuffer(const CommandBuffer& cmd, Buffer& src, vec2u extent, vec2i offset) {
    copyBufferLayer(cmd, src, extent, offset, 0);
}

void Image::copyBufferLayer(const CommandBuffer& cmd, Buffer& src, vec2u extent, vec2i offset, u32 layer) {
    checkQueueOwnership(cmd);

    if (extent.x == 0) {
        extent.x = extent_.x - offset.x;
    }
    if (extent.y == 0) {
        extent.y = extent_.y - offset.y;
    }

    MLE_ASSERT(extent.x > 0 && extent.y > 0);
    MLE_ASSERT_LOG(offset.x + extent.x <= extent_.x && offset.y + extent.y <= extent_.y, "{} {} {}", offset, extent, extent_);
    MLE_ASSERT(layer < array_layers_);

    vk::BufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = layer;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = vk::Offset3D{offset.x, offset.y, 0};
    region.imageExtent = toVkExtent3D(extent);

    transitionState(cmd, State::TRANSFER_DST);

    cmd().copyBufferToImage(src.get(), o_, vk::ImageLayout::eTransferDstOptimal, region);
}

void Image::copyImage(const CommandBuffer& cmd, Image& src, vec2u extent, vec2i src_offset, vec2i dst_offset) {
    checkQueueOwnership(cmd);
    src.checkQueueOwnership(cmd);

    if (extent.x == 0) {
        extent.x = src.getExtent().x - src_offset.x;
    }
    if (extent.y == 0) {
        extent.y = src.getExtent().y - src_offset.y;
    }

    MLE_ASSERT(extent.x > 0 && extent.y > 0);
    MLE_ASSERT(src_offset.x + extent.x <= src.getExtent().x && src_offset.y + extent.y <= src.getExtent().y);
    MLE_ASSERT(dst_offset.x + extent.x <= extent_.x && dst_offset.y + extent.y <= extent_.y);

    vk::ImageCopy2 region{};
    region.srcSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
    region.srcSubresource.mipLevel = 0;
    region.srcSubresource.baseArrayLayer = 0;
    region.srcSubresource.layerCount = 1;
    region.srcOffset = vk::Offset3D{src_offset.x, src_offset.y, 0};
    region.dstSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
    region.dstSubresource.mipLevel = 0;
    region.dstSubresource.baseArrayLayer = 0;
    region.dstSubresource.layerCount = 1;
    region.dstOffset = vk::Offset3D{dst_offset.x, dst_offset.y, 0};
    region.extent = vk::Extent3D{extent.x, extent.y, 1};

    vk::CopyImageInfo2 copy_info{};
    copy_info.srcImage = src.get();
    copy_info.dstImage = o_;
    copy_info.srcImageLayout = vk::ImageLayout::eTransferSrcOptimal;
    copy_info.dstImageLayout = vk::ImageLayout::eTransferDstOptimal;
    copy_info.setRegions(region);

    src.transitionState(cmd, State::TRANSFER_SRC);
    transitionState(cmd, State::TRANSFER_DST);
    cmd().copyImage2(copy_info);
}

void Image::blitImage(const CommandBuffer& cmd, Image& src, Recti src_rect, Recti dst_rect) {
    checkQueueOwnership(cmd);
    src.checkQueueOwnership(cmd);

    if (src_rect.width() <= 0) {
        src_rect.setWidth(as<int>(src.getExtent().x) - src_rect.width());
    }
    if (src_rect.height() <= 0) {
        src_rect.setHeight(as<int>(src.getExtent().y) - src_rect.height());
    }
    if (dst_rect.width() <= 0) {
        dst_rect.setWidth(as<int>(extent_.x) - dst_rect.width());
    }
    if (dst_rect.height() <= 0) {
        dst_rect.setHeight(as<int>(extent_.y) - dst_rect.height());
    }

    MLE_ASSERT(src_rect.width() > 0 && src_rect.height() > 0);
    MLE_ASSERT(dst_rect.width() > 0 && dst_rect.height() > 0);
    MLE_ASSERT(src_rect.pos().x + src_rect.width() <= as<int>(src.getExtent().x) && src_rect.pos().y + src_rect.height() <= as<int>(src.getExtent().y));
    MLE_ASSERT(dst_rect.pos().x + dst_rect.width() <= as<int>(extent_.x) && dst_rect.pos().y + dst_rect.height() <= as<int>(extent_.y));

    vk::ImageBlit2 blit{};
    blit.srcSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
    blit.srcSubresource.mipLevel = 0;
    blit.srcSubresource.baseArrayLayer = 0;
    blit.srcSubresource.layerCount = 1;
    blit.srcOffsets[0].x = src_rect.pos().x;
    blit.srcOffsets[0].y = src_rect.pos().y;
    blit.srcOffsets[0].z = 0;
    blit.srcOffsets[1].x = src_rect.pos().x + src_rect.size().x;
    blit.srcOffsets[1].y = src_rect.pos().y + src_rect.size().y;
    blit.srcOffsets[1].z = 1;
    blit.dstSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
    blit.dstSubresource.mipLevel = 0;
    blit.dstSubresource.baseArrayLayer = 0;
    blit.dstSubresource.layerCount = 1;
    blit.dstOffsets[0].x = dst_rect.pos().x;
    blit.dstOffsets[0].y = dst_rect.pos().y;
    blit.dstOffsets[0].z = 0;
    blit.dstOffsets[1].x = dst_rect.pos().x + dst_rect.size().x;
    blit.dstOffsets[1].y = dst_rect.pos().y + dst_rect.size().y;
    blit.dstOffsets[1].z = 1;

    vk::BlitImageInfo2 blit_info{};
    blit_info.srcImage = src.get();
    blit_info.dstImage = o_;
    blit_info.srcImageLayout = vk::ImageLayout::eTransferSrcOptimal;
    blit_info.dstImageLayout = vk::ImageLayout::eTransferDstOptimal;
    blit_info.filter = vk::Filter::eLinear;
    blit_info.setRegions(blit);

    src.transitionState(cmd, State::TRANSFER_SRC);
    transitionState(cmd, State::TRANSFER_DST);
    cmd().blitImage2(blit_info);
}

namespace {
const Pipeline* getBlendPipeline() {
    static const Pipeline* pipeline;
    if (pipeline == nullptr) {
        Pipeline::CI pipeline_ci{};
        pipeline_ci.vertex_shader = &Renderer::i().shaderCache().get("mle/ui/rect.vert");
        pipeline_ci.fragment_shader = &Renderer::i().shaderCache().get("mle/blend.frag");
        std::array color_attachment_formats = {Renderer::i().vk().getVkImageFormat(ImageFormat::HDR_COLOR)};
        pipeline_ci.color_attachment_formats = color_attachment_formats;
        auto blend_attachments = Pipeline::makeDefaultBlendAttachments<1>();
        pipeline_ci.blend_attachments = blend_attachments;
        pipeline_ci.topology = vk::PrimitiveTopology::eTriangleStrip;
        pipeline_ci.cull_mode = vk::CullModeFlagBits::eNone;
        pipeline_ci.push_descriptor = 0;

        pipeline = &Renderer::i().pipelineCache().setPipeline("mle_ui_blend", pipeline_ci);
    }
    return pipeline;
}
}  // namespace

void Image::blend(const CommandBuffer& cmd, Image& src, f32 opacity, Recti src_rect, Recti dst_rect) {
    checkQueueOwnership(cmd);
    src.checkQueueOwnership(cmd);

    if (src_rect.width() <= 0) {
        src_rect.setWidth(as<int>(src.getExtent().x));
    }
    if (src_rect.height() <= 0) {
        src_rect.setHeight(as<int>(src.getExtent().y));
    }
    if (dst_rect.width() <= 0) {
        dst_rect.setWidth(as<int>(extent_.x));
    }
    if (dst_rect.height() <= 0) {
        dst_rect.setHeight(as<int>(extent_.y));
    }

    dst_rect = dst_rect.clamp({0, 0, as<int>(extent_.x), as<int>(extent_.y)});

    MLE_ASSERT(src_rect.width() > 0 && src_rect.height() > 0);
    MLE_ASSERT(dst_rect.width() > 0 && dst_rect.height() > 0);
    MLE_ASSERT(src_rect.pos().x + src_rect.width() <= as<int>(src.getExtent().x) && src_rect.pos().y + src_rect.height() <= as<int>(src.getExtent().y));
    MLE_ASSERT_LOG(dst_rect.pos().x + dst_rect.width() <= as<int>(extent_.x) && dst_rect.pos().y + dst_rect.height() <= as<int>(extent_.y),
                   "dst_rect:{} extent_:{}", dst_rect, extent_);

    transitionState(cmd, State::COLOR_ATT);
    src.transitionState(cmd, State::FS_READ);

    vk::RenderingInfo ri{};
    vk::RenderingAttachmentInfo color_att{};
    color_att.imageView = this->getDefaultView();
    color_att.imageLayout = vk::ImageLayout::eColorAttachmentOptimal;
    color_att.loadOp = vk::AttachmentLoadOp::eLoad;
    color_att.storeOp = vk::AttachmentStoreOp::eStore;

    ri.setColorAttachments(color_att);
    ri.renderArea.offset = vk::Offset2D{0, 0};
    ri.renderArea.extent = toVkExtent2D(extent_);
    ri.layerCount = 1;
    ri.viewMask = 0;

    cmd.get().beginRendering(ri);

    auto dst_f = dst_rect.asF32();
    vk::Viewport viewport;
    viewport.x = dst_f.pos().x;
    viewport.y = dst_f.pos().y;
    viewport.width = dst_f.width();
    viewport.height = dst_f.height();

    vk::Rect2D scissor;
    scissor.offset = vk::Offset2D{dst_rect.pos().x, dst_rect.pos().y};
    scissor.extent = toVkExtent2D(dst_rect.size());

    cmd.get().setViewport(0, viewport);
    cmd.get().setScissor(0, scissor);

    const auto* pipeline = getBlendPipeline();
    cmd.get().bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline->get());

    auto b0_0_in_tex = src.getDescriptorInfo();
    auto s0 = pipeline->makeWrites(0, nullptr, &b0_0_in_tex);

    cmd.get().pushDescriptorSetKHR(vk::PipelineBindPoint::eGraphics, pipeline->getPipelineLayout(), 0, s0);

    Rectf src_f = src_rect.asF32();
    vec2f src_extent_f = vec2f(src.getExtent());

    vec2f src_offset = src_f.pos() / src_extent_f;
    vec2f src_size = src_f.size() / src_extent_f;

    struct PC {
        vec2f in_offset;
        vec2f in_size;
        f32 opacity;
    } pc{};

    pc.in_offset = src_offset;
    pc.in_size = src_size;
    pc.opacity = opacity;

    cmd.get().pushConstants(pipeline->getPipelineLayout(), vk::ShaderStageFlagBits::eFragment, 0, sizeof(pc), &pc);

    cmd.get().draw(4, 1, 0, 0);

    cmd.get().endRendering();
}

BufferHnd Image::copyToBufferOTS(vec2u extent, vec2i offset) {
    if (extent.x == 0) {
        extent.x = extent_.x - offset.x;
    }
    if (extent.y == 0) {
        extent.y = extent_.y - offset.y;
    }

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(queue_data_idx_);

    Buffer::CI buffer_ci{};
    buffer_ci.size = as<usize>(extent.x) * extent.y * getChannelCount();
    buffer_ci.usage = vk::BufferUsageFlagBits::eTransferDst;
    buffer_ci.allocation_type = Buffer::CI::AllocationType::GPU_ONLY_HOST_READ;
    auto buffer = Buffer::createHnd(buffer_ci);

    transitionState(cmd, State::TRANSFER_SRC);

    vk::BufferImageCopy2 region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource.aspectMask = (format_ == ImageFormat::DEPTH) ? vk::ImageAspectFlagBits::eDepth : vk::ImageAspectFlagBits::eColor;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = vk::Offset3D{offset.x, offset.y, 0};
    region.imageExtent = vk::Extent3D{extent.x, extent.y, 1};

    vk::CopyImageToBufferInfo2 copy_info{};
    copy_info.srcImage = o_;
    copy_info.dstBuffer = buffer->get();
    copy_info.srcImageLayout = vk::ImageLayout::eTransferSrcOptimal;
    copy_info.setRegions(region);

    cmd().copyImageToBuffer2(copy_info);

    cmd_mgr.submitOTSWait(std::move(cmd));

    return buffer;
}

void Image::clear(const CommandBuffer& cmd, vk::ClearColorValue color) {
    checkQueueOwnership(cmd);

    transitionState(cmd, State::TRANSFER_DST);
    vk::ImageSubresourceRange range{};
    range.aspectMask = vk::ImageAspectFlagBits::eColor;
    range.baseMipLevel = 0;
    range.levelCount = 1;
    range.baseArrayLayer = 0;
    range.layerCount = array_layers_;
    cmd().clearColorImage(o_, vk::ImageLayout::eTransferDstOptimal, color, range);
}

void Image::clear(const CommandBuffer& cmd, vk::ClearDepthStencilValue depth) {
    checkQueueOwnership(cmd);

    transitionState(cmd, State::TRANSFER_DST);
    vk::ImageSubresourceRange range{};
    range.aspectMask = vk::ImageAspectFlagBits::eDepth;
    range.baseMipLevel = 0;
    range.levelCount = 1;
    range.baseArrayLayer = 0;
    range.layerCount = array_layers_;
    cmd().clearDepthStencilImage(o_, vk::ImageLayout::eTransferDstOptimal, depth, range);
}

BufferHnd Image::copyRaw(CommandBuffer& cmd, const RawData& data, vec2i offset) {
    return copyRawLayer(cmd, data, 0, offset);
}

BufferHnd Image::copyRawLayer(CommandBuffer& cmd, const RawData& data, u32 layer) {
    return copyRawLayer(cmd, data, layer, {});
}

BufferHnd Image::copyRawLayer(const CommandBuffer& cmd, const RawData& data, u32 layer, vec2i offset) {
    Buffer::CI staging_ci{};
    staging_ci.size = data.pixels.size();
    staging_ci.usage = vk::BufferUsageFlagBits::eTransferSrc;
    staging_ci.allocation_type = Buffer::CI::AllocationType::STAGING;

    MLE_ASSERT(offset.x + data.extent.x <= extent_.x && offset.y + data.extent.y <= extent_.y);
    MLE_ASSERT(data.channels == getChannelCount());
    MLE_ASSERT(layer < array_layers_);

    auto staging = Buffer::createHnd(staging_ci);

    staging->write(data.pixels.data(), data.pixels.size());

    copyBufferLayer(cmd, *staging, data.extent, offset, layer);

    return staging;
}

void Image::saveToPng(const std::string& path) {
    auto buffer = copyToBufferOTS();

    void* data = buffer->map();

    // PNG wants RGBA, the COLOR format is usually BGRA.
    if (vk_format_ == vk::Format::eB8G8R8A8Unorm || vk_format_ == vk::Format::eB8G8R8A8Srgb) {
        const std::span pixels(as<u8*>(data), buffer->getSize());
        for (usize i = 0; i + 3 < pixels.size(); i += 4) {
            std::swap(pixels[i], pixels[i + 2]);
        }
    }

    int res = stbi_write_png(path.c_str(), extent_.x, extent_.y, getChannelCount(), data, extent_.x * getChannelCount());

    buffer->unmap();

    if (res == 0) {
        MLE_E("Failed to save image to {}", path);
    }
}

Expected<Image::RawData> Image::readFile(const std::string& path, int desired_channels) {
    MLE_ASSERT_LOG(!path.empty(), "Image path is empty");

    if (std::filesystem::exists(path) == false) {
        MLE_E("File does not exist: {}", path);
        return std::unexpected(Result::NOT_FOUND);
    }

    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, &channels, desired_channels);
    if (pixels == nullptr || width <= 0 || height <= 0 || channels <= 0) {
        MLE_E("Problem loading image: {}, pixels: {}, w: {}, h: {}, c: {}, reason: {}", path, as<void*>(pixels), width, height, channels,
              stbi_failure_reason());
        stbi_image_free(pixels);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }

    if (desired_channels) {
        channels = desired_channels;
    }

    Image::RawData data;
    data.extent = vec2u{as<u32>(width), as<u32>(height)};
    data.channels = channels;
    data.pixels.resize(as<usize>(width) * height * channels);
    std::memcpy(data.pixels.data(), pixels, data.pixels.size());

    stbi_image_free(pixels);
    return data;
}

Expected<Image::CubemapRawData> Image::readCubemapFolder(const std::string& folder, int desired_channels, bool srgb) {
    MLE_ASSERT_LOG(!folder.empty(), "Cubemap folder is empty");

    if (desired_channels != 4) {
        MLE_E("Cubemap images require 4 desired channels, got {}", desired_channels);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }

    const auto cubemap_path = std::filesystem::path{"res/textures"} / folder;
    std::error_code ec;
    if (!std::filesystem::exists(cubemap_path, ec)) {
        return std::unexpected(ec ? Result::FAILED_TO_OPEN : Result::NOT_FOUND);
    }
    if (ec || !std::filesystem::is_directory(cubemap_path, ec)) {
        return std::unexpected(ec ? Result::FAILED_TO_OPEN : Result::INVALID_ARGUMENT);
    }

    usize entry_count = 0;
    std::filesystem::directory_iterator it{cubemap_path, std::filesystem::directory_options::none, ec};
    const std::filesystem::directory_iterator end;
    while (!ec && it != end) {
        const auto& entry = *it;
        const std::string filename = entry.path().filename().string();
        const bool expected_face =
            std::ranges::any_of(CUBEMAP_FACE_NAMES, [&filename](std::string_view face) { return filename == std::string{face} + ".png"; });
        if (!expected_face || !entry.is_regular_file(ec)) {
            MLE_E("Cubemap folder contains unsupported entry: {}", entry.path().string());
            return std::unexpected(ec ? Result::FAILED_TO_OPEN : Result::INVALID_ARGUMENT);
        }
        ++entry_count;
        it.increment(ec);
    }
    if (ec) {
        MLE_E("Could not inspect cubemap folder {}: {}", cubemap_path.string(), ec.message());
        return std::unexpected(Result::FAILED_TO_OPEN);
    }
    if (entry_count != CUBEMAP_FACE_NAMES.size()) {
        MLE_E("Cubemap folder must contain exactly {} face files: {}", CUBEMAP_FACE_NAMES.size(), cubemap_path.string());
        return std::unexpected(Result::INVALID_ARGUMENT);
    }

    CubemapRawData data;
    for (usize i = 0; i < CUBEMAP_FACE_NAMES.size(); ++i) {
        const auto face_path = cubemap_path / (std::string{CUBEMAP_FACE_NAMES[i]} + ".png");
        auto face = readFile(face_path.string(), desired_channels);
        if (!face.has_value()) {
            return std::unexpected(face.error());
        }

        face->srgb = srgb;
        if (face->extent.x != face->extent.y) {
            MLE_E("Cubemap face is not square: {}", face_path.string());
            return std::unexpected(Result::INVALID_ARGUMENT);
        }
        if (i != 0 && (face->extent != data[0].extent || face->channels != data[0].channels)) {
            MLE_E("Cubemap face does not match {}: {}", cubemap_path.string(), face_path.string());
            return std::unexpected(Result::INVALID_ARGUMENT);
        }
        data[i] = std::move(*face);
    }
    return data;
}

ImageHnd Image::createCubemapHnd(const CubemapRawData& data) {
    const auto& first_face = data[0];
    MLE_ASSERT(first_face.extent.x > 0 && first_face.extent.y > 0);
    MLE_ASSERT(first_face.extent.x == first_face.extent.y);
    MLE_ASSERT(first_face.channels == 4);
    for (const auto& face : data) {
        MLE_ASSERT(face.extent == first_face.extent);
        MLE_ASSERT(face.channels == first_face.channels);
        MLE_ASSERT(face.srgb == first_face.srgb);
    }

    CI ci{};
    ci.extent = first_face.extent;
    ci.format = first_face.srgb ? Format::TEXTURE_4SRGB : Format::TEXTURE_4U;
    ci.extra_usage = vk::ImageUsageFlagBits::eTransferDst;
    ci.array_layers = as<u32>(data.size());
    ci.view_type = vk::ImageViewType::eCube;
    ci.create_flags = vk::ImageCreateFlagBits::eCubeCompatible;
    auto image = createHnd(ci);

    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto transfer_cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    std::array<BufferHnd, 6> staging_buffers;
    for (u32 layer = 0; layer < data.size(); ++layer) {
        staging_buffers[layer] = image->copyRawLayer(transfer_cmd, data[layer], layer);
    }
    cmd_mgr.submitOTSWait(std::move(transfer_cmd));

    image->ownershipReleaseOTSAcquireOTSWait(GCmdType::GRAPHICS);
    auto graphics_cmd = cmd_mgr.getOTS(GCmdType::GRAPHICS);
    image->transitionState(graphics_cmd, State::FS_READ);
    cmd_mgr.submitOTSWait(std::move(graphics_cmd));

    return image;
}

[[nodiscard]] int Image::getChannelCount() const {
    switch (format_) {
        case ImageFormat::TEXTURE_4U:
        case ImageFormat::TEXTURE_4SRGB:
        case ImageFormat::STORAGE_4U8:
        case ImageFormat::COLOR:
        case ImageFormat::HDR_COLOR:
        case ImageFormat::GBUF_PARAMS:
            return 4;
        case ImageFormat::NORMALS:
        case ImageFormat::TEXTURE_2U:
            return 2;
        case ImageFormat::DEPTH:
        case ImageFormat::TEXTURE_1U:
        case ImageFormat::OBJECT_ID:
        case ImageFormat::STORAGE_F32:
        case ImageFormat::STORAGE_U32:
            return 1;
        default:
            MLE_UNREACHABLE_LOG("Unsupported image format: {}", as<u32>(format_));
    }
};

void Image::transitionLayout(const CommandBuffer& cmd, TransitionLayoutInfo info) {
    if (layout_ == info.new_layout) {
        return;
    }

    checkQueueOwnership(cmd);

    vk::ImageMemoryBarrier2 barrier{};
    barrier.oldLayout = layout_;
    barrier.newLayout = info.new_layout;
    barrier.srcStageMask = info.src_stage_mask;
    barrier.srcAccessMask = info.src_access_mask;
    barrier.dstStageMask = info.dst_stage_mask;
    barrier.dstAccessMask = info.dst_access_mask;
    barrier.image = o_;
    barrier.subresourceRange.aspectMask = (usage_ & vk::ImageUsageFlagBits::eDepthStencilAttachment)
                                              ? vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil
                                              : vk::ImageAspectFlagBits::eColor;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = array_layers_;

    vk::DependencyInfo dep_info{};
    dep_info.setImageMemoryBarriers(barrier);

    cmd().pipelineBarrier2(dep_info);

    layout_ = barrier.newLayout;
}

constexpr Image::StateProps Image::getStateProps(State state) {
    switch (state) {
        case State::INITIAL:
            return {.layout = vk::ImageLayout::eUndefined, .stage = {}, .access = {}};
        case State::PRESENT:
            // Matches the stage of the acquire and present semaphores, so the transitions are ordered with them.
            return {.layout = vk::ImageLayout::ePresentSrcKHR, .stage = vk::PipelineStageFlagBits2::eAllCommands, .access = {}};
        case State::TRANSFER_SRC:
            return {
                .layout = vk::ImageLayout::eTransferSrcOptimal, .stage = vk::PipelineStageFlagBits2::eTransfer, .access = vk::AccessFlagBits2::eTransferRead};
        case State::TRANSFER_DST:
            return {
                .layout = vk::ImageLayout::eTransferDstOptimal, .stage = vk::PipelineStageFlagBits2::eTransfer, .access = vk::AccessFlagBits2::eTransferWrite};
        case State::COLOR_ATT:
            return {.layout = vk::ImageLayout::eAttachmentOptimal,
                    .stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    .access = vk::AccessFlagBits2::eColorAttachmentWrite | vk::AccessFlagBits2::eColorAttachmentRead};
        case State::DEPTH_ATT:
            return {.layout = vk::ImageLayout::eAttachmentOptimal,
                    .stage = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
                    .access = vk::AccessFlagBits2::eDepthStencilAttachmentWrite};
        case State::FS_READ:
            return {.layout = vk::ImageLayout::eShaderReadOnlyOptimal,
                    .stage = vk::PipelineStageFlagBits2::eFragmentShader,
                    .access = vk::AccessFlagBits2::eShaderRead};
        case State::COMPUTE_RW:
            return {.layout = vk::ImageLayout::eGeneral,
                    .stage = vk::PipelineStageFlagBits2::eComputeShader,
                    .access = vk::AccessFlagBits2::eShaderWrite | vk::AccessFlagBits2::eShaderRead};
        case State::COMPUTE_R:
            return {
                .layout = vk::ImageLayout::eReadOnlyOptimal, .stage = vk::PipelineStageFlagBits2::eComputeShader, .access = vk::AccessFlagBits2::eShaderRead};
        default:
            MLE_UNREACHABLE_LOG("Invalid state: {}", state);
            break;
    }
}

void Image::transitionState(const CommandBuffer& cmd, State state) {
    if (state == state_) {
        return;
    }

    auto current_state_props = getStateProps(state_);
    auto new_state_props = getStateProps(state);

    // The first use of a swapchain image also has to wait for its acquire semaphore.
    if (state_ == State::INITIAL && format_ == Format::SWAPCHAIN) {
        current_state_props.stage = getStateProps(State::PRESENT).stage;
    }

    TransitionLayoutInfo info = {};
    info.new_layout = new_state_props.layout;
    info.src_stage_mask = current_state_props.stage;
    info.src_access_mask = current_state_props.access;
    info.dst_stage_mask = new_state_props.stage;
    info.dst_access_mask = new_state_props.access;

    transitionLayout(cmd, info);

    state_ = state;
}

void Image::ownershipRelease(const CommandBuffer& cmd, QueueDataIdx dst_queue_data_idx) {
    if (dst_queue_data_idx == queue_data_idx_) {
        return;
    }

    vk::ImageMemoryBarrier2 mb{};
    mb.srcStageMask = vk::PipelineStageFlagBits2::eAllCommands;
    mb.srcAccessMask = vk::AccessFlagBits2::eMemoryWrite | vk::AccessFlagBits2::eMemoryRead;
    mb.dstStageMask = vk::PipelineStageFlagBits2::eNone;
    mb.dstAccessMask = vk::AccessFlagBits2::eNone;
    mb.srcQueueFamilyIndex = Renderer::i().cmdMgr().queueFamilyIdx(queue_data_idx_);
    mb.dstQueueFamilyIndex = Renderer::i().cmdMgr().queueFamilyIdx(dst_queue_data_idx);
    // Must match the layouts in ownershipAcquire. An undefined layout would let the driver discard the contents.
    mb.oldLayout = layout_;
    mb.newLayout = layout_;
    mb.image = o_;
    mb.subresourceRange.aspectMask = (usage_ & vk::ImageUsageFlagBits::eDepthStencilAttachment)
                                         ? vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil
                                         : vk::ImageAspectFlagBits::eColor;
    mb.subresourceRange.baseMipLevel = 0;
    mb.subresourceRange.levelCount = 1;
    mb.subresourceRange.baseArrayLayer = 0;
    mb.subresourceRange.layerCount = array_layers_;

    vk::DependencyInfo dep{};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &mb;

    cmd().pipelineBarrier2(dep);

    prev_queue_data_idx_ = queue_data_idx_;
    queue_data_idx_ = INVALID_QUEUE;
}

std::optional<Semaphore> Image::ownershipReleaseOTS(QueueDataIdx dst_queue_data_idx) {
    if (dst_queue_data_idx == queue_data_idx_) {
        return {};
    }

    auto cmd = Renderer::i().cmdMgr().getOTS(queue_data_idx_);

    ownershipRelease(cmd, dst_queue_data_idx);

    vk::CommandBufferSubmitInfo command_buffer_info{};
    command_buffer_info.commandBuffer = cmd.get();
    command_buffer_info.deviceMask = 0;

    vk::SubmitInfo2 submit_info{};
    submit_info.setCommandBufferInfos(command_buffer_info);

    auto semaphore = Renderer::i().syncMgr().acquireSemaphore();

    vk::SemaphoreSubmitInfo signal_info{};
    signal_info.semaphore = semaphore.get();
    signal_info.stageMask = vk::PipelineStageFlagBits2::eAllCommands;
    submit_info.setSignalSemaphoreInfos(signal_info);

    Renderer::i().cmdMgr().submitOTSAsync(std::move(cmd), submit_info);

    return semaphore;
}

void Image::ownershipAcquire(const CommandBuffer& cmd, vk::PipelineStageFlags2 dst_stage_mask, vk::AccessFlags2 dst_access_mask) {
    auto next_queue_data_idx = cmd.queueDataIdx();
    // Releasing to the current queue is a no-op, so there is no transfer to complete, only earlier writes to synchronize with.
    const bool same_queue = queue_data_idx_ == next_queue_data_idx;
    if (!same_queue) {
        MLE_ASSERT_LOG(queue_data_idx_ == INVALID_QUEUE, "Release wasn't called.");
        MLE_ASSERT(prev_queue_data_idx_ != INVALID_QUEUE && prev_queue_data_idx_ != NO_QUEUE);
    }

    vk::ImageMemoryBarrier2 mb{};
    mb.dstStageMask = dst_stage_mask;
    mb.dstAccessMask = dst_access_mask;
    if (same_queue) {
        mb.srcStageMask = vk::PipelineStageFlagBits2::eAllCommands;
        mb.srcAccessMask = vk::AccessFlagBits2::eMemoryWrite;
        mb.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
        mb.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
    } else {
        mb.srcStageMask = vk::PipelineStageFlagBits2::eNone;
        mb.srcAccessMask = vk::AccessFlagBits2::eNone;
        mb.srcQueueFamilyIndex = Renderer::i().cmdMgr().queueFamilyIdx(prev_queue_data_idx_);
        mb.dstQueueFamilyIndex = Renderer::i().cmdMgr().queueFamilyIdx(next_queue_data_idx);
    }
    mb.oldLayout = layout_;
    mb.newLayout = layout_;
    mb.image = o_;
    mb.subresourceRange.aspectMask = (usage_ & vk::ImageUsageFlagBits::eDepthStencilAttachment)
                                         ? vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil
                                         : vk::ImageAspectFlagBits::eColor;
    mb.subresourceRange.baseMipLevel = 0;
    mb.subresourceRange.levelCount = 1;
    mb.subresourceRange.baseArrayLayer = 0;
    mb.subresourceRange.layerCount = array_layers_;

    vk::DependencyInfo dep{};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &mb;

    cmd().pipelineBarrier2(dep);

    queue_data_idx_ = next_queue_data_idx;
    prev_queue_data_idx_ = NO_QUEUE;
}

std::optional<Semaphore> Image::ownershipReleaseOTSAcquire(CommandBuffer& cmd, vk::PipelineStageFlags2 dst_stage_mask, vk::AccessFlags2 dst_access_mask) {
    if (queue_data_idx_ == NO_QUEUE) {
        queue_data_idx_ = cmd.queueDataIdx();
        return {};
    }
    if (queue_data_idx_ == cmd.queueDataIdx()) {
        return {};
    }

    auto semaphore = ownershipReleaseOTS(cmd.queueDataIdx());
    ownershipAcquire(cmd, dst_stage_mask, dst_access_mask);
    return semaphore;
}

void Image::ownershipAcquireOTSWait(QueueDataIdx dst_queue_data_idx) {
    if (queue_data_idx_ == NO_QUEUE) {
        queue_data_idx_ = dst_queue_data_idx;
        return;
    }
    if (queue_data_idx_ == dst_queue_data_idx) {
        return;
    }
    MLE_ASSERT_LOG(queue_data_idx_ == INVALID_QUEUE, "Release wasn't called.");

    auto cmd = Renderer::i().cmdMgr().getOTS(dst_queue_data_idx);

    ownershipAcquire(cmd);

    Renderer::i().cmdMgr().submitOTSWait(std::move(cmd));
}

void Image::ownershipReleaseOTSAcquireOTSWait(GCmdType type) {
    MLE_ASSERT(queue_data_idx_ != INVALID_QUEUE);

    auto queue_data_idx = Renderer::i().cmdMgr().queueDataIdx(type);
    if (queue_data_idx_ == NO_QUEUE) {
        queue_data_idx_ = queue_data_idx;
        return;
    }
    if (queue_data_idx_ == queue_data_idx) {
        return;
    }

    auto cmd = Renderer::i().cmdMgr().getOTS(queue_data_idx);

    auto semaphore = ownershipReleaseOTSAcquire(cmd);

    vk::SemaphoreSubmitInfo wait_info{};
    if (semaphore.has_value()) {
        wait_info.semaphore = semaphore->get();
        wait_info.stageMask = vk::PipelineStageFlagBits2::eAllCommands;
    }

    vk::CommandBufferSubmitInfo command_buffer_info{};
    command_buffer_info.commandBuffer = cmd.get();
    command_buffer_info.deviceMask = 0;

    vk::SubmitInfo2 submit_info{};
    if (semaphore.has_value()) {
        submit_info.setWaitSemaphoreInfos(wait_info);
    }
    submit_info.setCommandBufferInfos(command_buffer_info);

    Renderer::i().cmdMgr().submitOTSWait(std::move(cmd), submit_info);
}

constexpr u32 Image::getFormatChannelCount(vk::Format format) noexcept {
    switch (format) {
        case vk::Format::eR8Unorm:
        case vk::Format::eR8Snorm:
        case vk::Format::eR8Uint:
        case vk::Format::eR8Sint:
        case vk::Format::eR16Sfloat:
        case vk::Format::eR16Unorm:
        case vk::Format::eR16Snorm:
        case vk::Format::eR16Uint:
        case vk::Format::eR16Sint:
        case vk::Format::eR32Sfloat:
        case vk::Format::eR32Uint:
        case vk::Format::eR32Sint:
        case vk::Format::eD16Unorm:
        case vk::Format::eD32Sfloat:
        case vk::Format::eS8Uint:
            return 1;

        case vk::Format::eR8G8Unorm:
        case vk::Format::eR8G8Snorm:
        case vk::Format::eR8G8Uint:
        case vk::Format::eR8G8Sint:
        case vk::Format::eR16G16Sfloat:
        case vk::Format::eR16G16Unorm:
        case vk::Format::eR16G16Snorm:
        case vk::Format::eR16G16Uint:
        case vk::Format::eR16G16Sint:
        case vk::Format::eR32G32Sfloat:
        case vk::Format::eR32G32Uint:
        case vk::Format::eR32G32Sint:
        case vk::Format::eD24UnormS8Uint:
        case vk::Format::eD32SfloatS8Uint:
            return 2;

        case vk::Format::eR8G8B8Unorm:
        case vk::Format::eR8G8B8Snorm:
        case vk::Format::eR8G8B8Uint:
        case vk::Format::eR8G8B8Sint:
        case vk::Format::eR16G16B16Sfloat:
        case vk::Format::eR16G16B16Unorm:
        case vk::Format::eR16G16B16Snorm:
        case vk::Format::eR16G16B16Uint:
        case vk::Format::eR16G16B16Sint:
        case vk::Format::eR32G32B32Sfloat:
        case vk::Format::eR32G32B32Uint:
        case vk::Format::eR32G32B32Sint:
            return 3;

        case vk::Format::eR8G8B8A8Unorm:
        case vk::Format::eR8G8B8A8Snorm:
        case vk::Format::eR8G8B8A8Uint:
        case vk::Format::eR8G8B8A8Sint:
        case vk::Format::eB8G8R8A8Unorm:
        case vk::Format::eB8G8R8A8Srgb:
        case vk::Format::eR16G16B16A16Sfloat:
        case vk::Format::eR16G16B16A16Unorm:
        case vk::Format::eR16G16B16A16Snorm:
        case vk::Format::eR16G16B16A16Uint:
        case vk::Format::eR16G16B16A16Sint:
        case vk::Format::eR32G32B32A32Sfloat:
        case vk::Format::eR32G32B32A32Uint:
        case vk::Format::eR32G32B32A32Sint:
            return 4;

        default:
            MLE_UNREACHABLE_LOG("Unsupported format: {}", to_string(format));
    }
}

[[nodiscard]] vk::DescriptorImageInfo Image::getDescriptorInfo(vk::Sampler sampler, vk::ImageView view) const {
    vk::DescriptorImageInfo info{};
    info.imageView = view ? view : getDefaultView();
    info.sampler = sampler ? sampler : Renderer::i().textureCache().getSampler();
    info.imageLayout = layout_;
    return info;
}

void Image::logAliveObjects() {
    if constexpr (IS_DEBUG_BUILD) {
        auto [m, v] = getAliveObjects();
        std::scoped_lock lock(m);
        if (v.empty()) {
            MLE_I("No alive images!");
        } else {
            for (const auto* i : v) {
                MLE_C("Alive image: {}", *i);
            }
        }
    }
};
}  // namespace mle
