#pragma once

#include "mle/core/Assert.h"
#include "mle/core/Logger.h"
#include "mle/math/Types.h"
#include "mle/renderer/VulkanHpp.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
class Renderer;
class VkCtx;
class RendererCommandManager;

class Image;
using ImageHnd = std::unique_ptr<Image>;
using ImageRef = Image*;

class Buffer;
using BufferHnd = std::unique_ptr<Buffer>;
using BufferRef = Buffer*;

class Shader;
using ShaderHnd = std::unique_ptr<Shader>;
using ShaderRef = Shader*;

class CommandBuffer;
using CommandBufferHnd = std::unique_ptr<CommandBuffer>;
using CommandBufferRef = CommandBuffer*;

class RendererCommandManager;
class ResetCommandPool;

class Pipeline;
using PipelineHnd = std::unique_ptr<Pipeline>;
using PipelineRef = Pipeline*;

class TextureAtlas;
using TextureAtlasHnd = std::unique_ptr<TextureAtlas>;
using TextureAtlasRef = TextureAtlas*;

class Font;
using FontHnd = std::unique_ptr<Font>;
using FontRef = Font*;

class Mesh;
using MeshHnd = std::unique_ptr<Mesh>;
using MeshRef = Mesh*;

class Primitive;
using PrimitiveHnd = std::unique_ptr<Primitive>;
using PrimitiveRef = Primitive*;

class Skeleton;
using SkeletonHnd = std::unique_ptr<Skeleton>;
using SkeletonRef = Skeleton*;

class SkinBinding;
using SkinBindingHnd = std::unique_ptr<SkinBinding>;
using SkinBindingRef = SkinBinding*;

class AnimationClip;
using AnimationClipHnd = std::unique_ptr<AnimationClip>;
using AnimationClipRef = AnimationClip*;

class PipelineCache;

enum class GCmdType : u8 { GRAPHICS = 0, COMPUTE = 1, TRANSFER = 2, G = GRAPHICS, C = COMPUTE, T = TRANSFER };

using QueueDataIdx = u32;
constexpr QueueDataIdx NO_QUEUE = max<QueueDataIdx>() - 1;
constexpr QueueDataIdx INVALID_QUEUE = max<QueueDataIdx>();

enum class ImageFormat : u8 {
    DEPTH,
    TEXTURE_4U,
    TEXTURE_4SRGB,
    TEXTURE_2U,
    TEXTURE_1U,
    GBUF_PARAMS,
    NORMALS,
    COLOR,
    HDR_COLOR,
    OBJECT_ID,
    STORAGE_4U8,
    STORAGE_F32,
    STORAGE_U32,
    COUNT,
    SWAPCHAIN
};

constexpr u64 DEFAULT_TIMEOUT_NS = 1'000'000'000;

struct BufferSlice {
    BufferRef buffer{};
    vk::DeviceSize size = 0;
    vk::DeviceSize offset = 0;
};

struct AttachmentInfo {
    ImageRef image{};
    vk::ImageView view{};
    vk::AttachmentLoadOp load_op = vk::AttachmentLoadOp::eLoad;
    vk::AttachmentStoreOp store_op = vk::AttachmentStoreOp::eStore;
    vk::ClearValue clear_value{};
};

struct GBuffer {
    ImageHnd albedo;
    ImageHnd normal;
    ImageHnd params;
    ImageHnd emissive;
    ImageHnd depth;
};

}  // namespace mle

namespace fmt {
template <>
struct formatter<vk::Result> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(vk::Result result, FormatContext& ctx) const {
        return format_to(ctx.out(), "{}", vk::to_string(result));
    }
};

template <>
struct formatter<vk::Extent2D> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(vk::Extent2D const& extent, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}]", extent.width, extent.height);
    }
};

template <>
struct formatter<vk::Format> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(vk::Format format, FormatContext& ctx) const {
        return format_to(ctx.out(), "{}", vk::to_string(format));
    }
};

template <>

struct formatter<vk::DescriptorPoolSize> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const vk::DescriptorPoolSize& size, FormatContext& ctx) const {
        return format_to(ctx.out(), "{{type: {}, count: {}}}", vk::to_string(size.type), size.descriptorCount);
    }
};
}  // namespace fmt
