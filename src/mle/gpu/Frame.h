#pragma once

#include <type_traits>

#include "Buffer.h"

namespace mle {
class Image;

/// Memory that the CPU writes and the card reads, for one frame.
template <typename T>
struct FrameData {
    T* cpu = nullptr;   ///< Only for writing. Reading it is very slow.
    GpuPtr<T> gpu{};    ///< For shaders
    vk::Buffer buffer;  ///< The same place again, for indices and indirect draws. Another alloc() can have another buffer.
    u64 offset = 0;
};

/// What is being prepared between Gpu::beginFrame() and Gpu::endFrame(). Render thread only.
class GpuFrame final {
  public:
    MLE_NO_COPY_MOVE(GpuFrame)
    GpuFrame() = default;
    ~GpuFrame() = default;

    /// Counts the frames since the start, from 1.
    [[nodiscard]] u64 number() const { return number_; }
    /// 0 to FRAMES_IN_FLIGHT - 1, for things that exist once per frame in flight. The card has finished the last frame with this index.
    [[nodiscard]] u32 index() const { return as<u32>(number_ % FRAMES_IN_FLIGHT); }
    /// All commands of the frame.
    [[nodiscard]] vk::CommandBuffer cmd() const { return cmd_; }

    /// The next picture of the window, and the layout that it needs when the frame is over. Null when nobody can see the window, or when no
    /// Swapchain has begun the frame. Graph::show() draws into it.
    struct Picture {
        Image* image = nullptr;
        vk::ImageLayout after = vk::ImageLayout::eUndefined;
    };
    [[nodiscard]] const Picture& picture() const { return picture_; }

    /// const auto cam = frame.alloc<CameraData>();
    /// *cam.cpu = {.view = view};
    /// push.camera = cam.gpu;
    ///
    /// Any amount is fine, and it costs almost nothing. The values are random at first.
    template <typename T>
    [[nodiscard]] FrameData<T> alloc(usize count = 1) {
        static_assert(std::is_trivially_copyable_v<T> && alignof(T) <= ALIGNMENT);
        const auto [buffer, offset] = allocBytes(count * sizeof(T));
        return {.cpu = rAs<T*>(buffer->mapped_ + offset), .gpu = buffer->address() + offset, .buffer = buffer->vk(), .offset = offset};
    }

  private:
    friend class Commands;
    friend class Gpu;
    friend class Swapchain;

    static constexpr u64 ALIGNMENT = 256;  // No card wants more for uniforms.
    struct Place {
        const Buffer* buffer;
        u64 offset;
    };
    Place allocBytes(u64 bytes);

  private:
    u64 number_ = 0;
    vk::CommandBuffer cmd_;
    GpuPoint point_;  // When the card has finished it
    Picture picture_;

    BufferHnd memory_;
    vk::DescriptorSet view_set_;  // Of memory_, for Commands::view()
    u64 used_ = 0;
};
}  // namespace mle
