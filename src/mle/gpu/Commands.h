#pragma once

#include <span>
#include <string>
#include <type_traits>

#include "Pipelines.h"
#include "Uploader.h"
#include "mle/math/Types2D.h"

namespace mle {
/// Commands for the card, around a vk::CommandBuffer. It remembers what is bound, so there should be one for each command buffer. One thread
/// at a time.
///
/// Commands cmd{frame.cmd()};
/// cmd.bind(blur_, {.src = from.tex(), .dst = to.img()});  // A compiler error when the struct does not belong to the pipeline
/// cmd.dispatchPixels(to.extent());
///
/// Nothing here waits for work before it or changes the layout of an image. Barriers are the work of the caller.
class Commands {
  public:
    MLE_NO_COPY_MOVE(Commands)

    /// For the graphics queue. From now on, shaders in this command buffer can use the numbers of images. Record and submit it within one
    /// frame: when a shader changes, its old pipeline is gone two frames later.
    explicit Commands(vk::CommandBuffer cmd);
    ~Commands() = default;

    [[nodiscard]] vk::CommandBuffer vk() const { return cmd_; }

    // When a pipeline cannot be compiled, everything that is drawn or dispatched with it is left out.

    void bind(const AnyPipeline& pipeline);
    template <typename PC>
    void bind(const ComputePipeline<PC>& pipeline, const std::type_identity_t<PC>& constants) {
        bind(pipeline);
        push(constants);
    }
    template <typename PC>
    void bind(const GraphicsPipeline<PC>& pipeline, const std::type_identity_t<PC>& constants) {
        bind(pipeline);
        push(constants);
    }
    /// For the pipeline that is bound. They stay until the next ones.
    template <PushConstants PC>
    void push(const PC& constants) {
        pushAny(&constants, detail::pushInfo<PC>());
    }
    /// The data of a view for all shaders from now on: a camera and so on, MLE_VIEW in the shader. Only in a frame, on the render thread.
    template <typename T>
        requires(std::is_trivially_copyable_v<T> && sizeof(T) <= Heap::MAX_VIEW_BYTES)
    void view(const T& data) {
        viewAny({rAs<const u8*>(&data), sizeof(T)});
    }

    void dispatch(const vec3u& groups);
    /// As many groups as it takes to run the shader once for each pixel, or a few times more at the edges.
    void dispatchPixels(const vec2u& size);
    /// The buffer has a vk::DispatchIndirectCommand.
    void dispatchIndirect(vk::Buffer buffer, u64 offset);

    void viewport(const Rectf& area);
    void scissor(const Recti& area);
    void draw(u32 vertices, u32 instances = 1, u32 first_vertex = 0, u32 first_instance = 0);
    /// The buffer has u32 indices, or u16 with vk::IndexType::eUint16.
    void indices(vk::Buffer buffer, u64 offset = 0, vk::IndexType type = vk::IndexType::eUint32);
    void drawIndexed(u32 indices, u32 instances = 1, u32 first_index = 0, i32 vertex_offset = 0, u32 first_instance = 0);
    /// The buffer has one vk::DrawIndirectCommand or vk::DrawIndexedIndirectCommand after the other.
    void drawIndirect(vk::Buffer buffer, u64 offset, u32 draws);
    void drawIndexedIndirect(vk::Buffer buffer, u64 offset, u32 draws);

    // Copies. The images are in the layouts eTransferSrcOptimal and eTransferDstOptimal. A part without an extent is the whole mip, and
    // between two images it is enough when one part has it. Pixels in buffers have no gaps.

    void copy(vk::Buffer from, u64 from_offset, vk::Buffer to, u64 to_offset, u64 size);
    void copy(vk::Buffer from, u64 from_offset, const Image& to, const ImagePart& part = {});
    void copy(const Image& from, const ImagePart& part, vk::Buffer to, u64 to_offset);
    void copy(const Image& from, const ImagePart& from_part, const Image& to, const ImagePart& to_part);

    /// Debuggers show everything until endLabel() under this name.
    void beginLabel(const std::string& name);
    void endLabel();

  private:
    /// Nothing can run while the pipeline that is bound cannot be compiled.
    [[nodiscard]] bool canRun(vk::PipelineBindPoint point) const;
    void pushAny(const void* constants, const detail::PushInfo& info);
    void viewAny(std::span<const u8> data);

  private:
    vk::CommandBuffer cmd_;
    const detail::Pipeline* pipeline_ = nullptr;
    const detail::PipelineCode* code_ = nullptr;  // Nothing when it cannot be compiled
    detail::PushInfo pushed_;                     // The kind of the last push constants
};
}  // namespace mle
