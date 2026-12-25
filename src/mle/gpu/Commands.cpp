#include "Commands.h"

#include <cstring>

#include "Gpu.h"

namespace mle {
namespace {
constexpr auto COMPUTE = vk::PipelineBindPoint::eCompute;
constexpr auto GRAPHICS = vk::PipelineBindPoint::eGraphics;

vec2u extentOf(const Image& image, const ImagePart& part) {
    MLE_ASSERT(part.extent != vec2u{} || part.offset == vec2u{}, "image '{}': a part with an offset needs an extent", image.name());
    return part.extent == vec2u{} ? image.extent(part.mip) : part.extent;
}
vk::ImageSubresourceLayers layersOf(const Image& image, const ImagePart& part) {
    return {fmtInfo(image.format()).aspect, part.mip, part.layer, 1};
}
vk::Offset3D offsetOf(const ImagePart& part) {
    return {as<i32>(part.offset.x), as<i32>(part.offset.y), 0};
}
}  // namespace

Commands::Commands(vk::CommandBuffer cmd) :
    cmd_(cmd) {
    const auto& heap = Gpu::i().heap();
    for (const auto point : {COMPUTE, GRAPHICS}) {
        cmd_.bindDescriptorSets(point, heap.layout(), 0, heap.images(), {});
    }
}

void Commands::bind(const AnyPipeline& pipeline) {
    code_ = pipeline.use();
    pipeline_ = pipeline.pipeline_;
    if (code_ != nullptr) {
        cmd_.bindPipeline(pipeline_->point(), code_->vk);
    }
}

bool Commands::canRun(vk::PipelineBindPoint point) const {
    MLE_ASSERT(pipeline_ != nullptr, "bind() is missing");
    MLE_ASSERT(pipeline_->point() == point, "pipeline '{}' is for {}", pipeline_->name(), point == COMPUTE ? "drawing" : "computing");
    MLE_ASSERT(pipeline_->push.bytes == 0 || pipeline_->push == pushed_, "pipeline '{}' needs push constants: push() with {} is missing", pipeline_->name(),
               pipeline_->push.type);
    return code_ != nullptr;
}

void Commands::pushAny(const void* constants, const detail::PushInfo& info) {
    MLE_ASSERT(pipeline_ != nullptr, "bind() is missing");
    MLE_ASSERT(pipeline_->push == info, "pipeline '{}' has {} for push constants, not {}", pipeline_->name(), pipeline_->push.type, info.type);
    pushed_ = info;
    if (info.bytes > 0) {
        cmd_.pushConstants(Gpu::i().heap().layout(), Heap::STAGES, 0, info.bytes, constants);
    }
}

void Commands::viewAny(std::span<const u8> data) {
    const auto& heap = Gpu::i().heap();
    auto& frame = Gpu::i().frame();
    const auto memory = frame.alloc<u8>(data.size());
    std::memcpy(memory.cpu, data.data(), data.size());
    for (const auto point : {COMPUTE, GRAPHICS}) {
        cmd_.bindDescriptorSets(point, heap.layout(), 1, frame.view_set_, as<u32>(memory.offset));
    }
}

void Commands::dispatch(const vec3u& groups) {
    if (canRun(COMPUTE)) {
        cmd_.dispatch(groups.x, groups.y, groups.z);
    }
}

void Commands::dispatchPixels(const vec2u& size) {
    if (canRun(COMPUTE)) {
        const auto group = vec2u{code_->group};
        dispatch({(size + group - 1U) / group, 1});
    }
}

void Commands::dispatchIndirect(vk::Buffer buffer, u64 offset) {
    if (canRun(COMPUTE)) {
        cmd_.dispatchIndirect(buffer, offset);
    }
}

void Commands::viewport(const Rectf& area) {
    cmd_.setViewport(0, vk::Viewport{area.left(), area.top(), area.width(), area.height(), 0.0F, 1.0F});
}

void Commands::scissor(const Recti& area) {
    // Vulkan allows nothing to the left of an image or above it.
    const auto from = glm::max(area.min(), 0);
    const auto to = glm::max(area.max(), 0);
    cmd_.setScissor(0, vk::Rect2D{{from.x, from.y}, {as<u32>(to.x - from.x), as<u32>(to.y - from.y)}});
}

void Commands::draw(u32 vertices, u32 instances, u32 first_vertex, u32 first_instance) {
    if (canRun(GRAPHICS)) {
        cmd_.draw(vertices, instances, first_vertex, first_instance);
    }
}

void Commands::indices(vk::Buffer buffer, u64 offset, vk::IndexType type) {
    cmd_.bindIndexBuffer(buffer, offset, type);
}

void Commands::drawIndexed(u32 indices, u32 instances, u32 first_index, i32 vertex_offset, u32 first_instance) {
    if (canRun(GRAPHICS)) {
        cmd_.drawIndexed(indices, instances, first_index, vertex_offset, first_instance);
    }
}

void Commands::drawIndirect(vk::Buffer buffer, u64 offset, u32 draws) {
    if (canRun(GRAPHICS)) {
        cmd_.drawIndirect(buffer, offset, draws, sizeof(vk::DrawIndirectCommand));
    }
}

void Commands::drawIndexedIndirect(vk::Buffer buffer, u64 offset, u32 draws) {
    if (canRun(GRAPHICS)) {
        cmd_.drawIndexedIndirect(buffer, offset, draws, sizeof(vk::DrawIndexedIndirectCommand));
    }
}

void Commands::copy(vk::Buffer from, u64 from_offset, vk::Buffer to, u64 to_offset, u64 size) {
    const vk::BufferCopy2 region{.srcOffset = from_offset, .dstOffset = to_offset, .size = size};
    cmd_.copyBuffer2({.srcBuffer = from, .dstBuffer = to, .regionCount = 1, .pRegions = &region});
}

void Commands::copy(vk::Buffer from, u64 from_offset, const Image& to, const ImagePart& part) {
    const auto extent = extentOf(to, part);
    const vk::BufferImageCopy2 region{
        .bufferOffset = from_offset, .imageSubresource = layersOf(to, part), .imageOffset = offsetOf(part), .imageExtent = {extent.x, extent.y, 1}};
    cmd_.copyBufferToImage2(
        {.srcBuffer = from, .dstImage = to.vk(), .dstImageLayout = vk::ImageLayout::eTransferDstOptimal, .regionCount = 1, .pRegions = &region});
}

void Commands::copy(const Image& from, const ImagePart& part, vk::Buffer to, u64 to_offset) {
    const auto extent = extentOf(from, part);
    const vk::BufferImageCopy2 region{
        .bufferOffset = to_offset, .imageSubresource = layersOf(from, part), .imageOffset = offsetOf(part), .imageExtent = {extent.x, extent.y, 1}};
    cmd_.copyImageToBuffer2(
        {.srcImage = from.vk(), .srcImageLayout = vk::ImageLayout::eTransferSrcOptimal, .dstBuffer = to, .regionCount = 1, .pRegions = &region});
}

void Commands::copy(const Image& from, const ImagePart& from_part, const Image& to, const ImagePart& to_part) {
    const bool only_target_knows = from_part.extent == vec2u{} && to_part.extent != vec2u{};
    const auto extent = only_target_knows ? to_part.extent : extentOf(from, from_part);
    MLE_ASSERT(to_part.extent == vec2u{} || to_part.extent == extent, "'{}' to '{}': both parts of a copy need the same extent", from.name(), to.name());
    const vk::ImageCopy2 region{
        .srcSubresource = layersOf(from, from_part),
        .srcOffset = offsetOf(from_part),
        .dstSubresource = layersOf(to, to_part),
        .dstOffset = offsetOf(to_part),
        .extent = {extent.x, extent.y, 1},
    };
    cmd_.copyImage2({
        .srcImage = from.vk(),
        .srcImageLayout = vk::ImageLayout::eTransferSrcOptimal,
        .dstImage = to.vk(),
        .dstImageLayout = vk::ImageLayout::eTransferDstOptimal,
        .regionCount = 1,
        .pRegions = &region,
    });
}

void Commands::beginLabel(const std::string& name) {
    if (Gpu::i().debugUtils()) {
        cmd_.beginDebugUtilsLabelEXT({.pLabelName = name.c_str()});
    }
}

void Commands::endLabel() {
    if (Gpu::i().debugUtils()) {
        cmd_.endDebugUtilsLabelEXT();
    }
}
}  // namespace mle
