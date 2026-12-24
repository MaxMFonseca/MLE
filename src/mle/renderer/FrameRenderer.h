#pragma once

#include <condition_variable>
#include <functional>

#include "Buffer.h"
#include "CommandManager.h"
#include "Image.h"
#include "Types.h"
#include "Utils.h"
#include "mle/core/CVar.h"
#include "mle/core/Profiler.h"
#include "mle/utils/Color.h"
#include "mle/window/Events.h"
#include "vulkan/vulkan.hpp"

namespace mle {
class FrameRenderer final {
  public:
    static constexpr usize NO_FRAME = max<usize>();
    using PresentPassFn = std::function<void(CommandBuffer& cmd, Image& src, Image& swapchain)>;

    enum class PresentMode : u8 { FIFO, MAILBOX, IMMEDIATE };

  private:
    struct FrameData {
        ResetCommandPool cmd_pool;

        vk::Semaphore image_available_semaphore;
        vk::Fence render_finished_fence;
        vk::QueryPool query_pool;

        std::mutex delete_stack_mutex;
        std::vector<std::move_only_function<void(void)>> delete_stack;

        std::vector<CommandBuffer> secondary_cmd_buffers{};

        std::map<vk::BufferUsageFlags, std::vector<std::pair<BufferHnd, usize>>> host_visible_buffers;
    };

  public:
    MLE_NO_COPY_MOVE(FrameRenderer);

    ~FrameRenderer();

    [[nodiscard]] bool inFrame() const { return current_frame_ != NO_FRAME; }
    void assertInFrame() const { MLE_ASSERT(inFrame(), "Not in frame!"); }
    void assertNotInFrame() const { MLE_ASSERT(!inFrame(), "In frame!"); }

    void waitStoped();
    void pause();
    void resume();

    [[nodiscard]] auto getSwapchainFormat() const { return surface_format_.format; }
    [[nodiscard]] auto getSwapchianImageUsage() const { return swapchain_usage_; }
    [[nodiscard]] auto getSwapchainExtent() const { return swapchain_extent_; }
    [[nodiscard]] auto getCurrentFrameId() const { return current_frame_; }
    [[nodiscard]] auto getDefaultClearColor() const { return default_clear_color_; }

    [[nodiscard]] CommandBuffer& cmd() {
        assertInFrame();
        return current_primary_cmd_;
    }
    CommandBuffer getSecondaryCommandBuffer();

    BufferSlice getHostVisibleBuffer(usize size, vk::BufferUsageFlags usage);

    void addToFrameDeleteStack(std::move_only_function<void(void)>&& func);
    void deleteAfterFrame(BufferHnd&& buffer);
    void deleteAfterFrame(ImageHnd&& image);

    void addToGC(std::move_only_function<void(void)>&& func);
    void addToGC(BufferHnd&& buffer);
    void addToGC(ImageHnd&& image);

    void callOnNextFrameBegin(std::move_only_function<void(void)>&& func);

    /// Overrides the final present operation. The callback records commands that write `src` into `swapchain`.
    /// FrameRenderer transitions the swapchain image to PRESENT after the callback returns.
    void setPresentPass(PresentPassFn pass);
    void resetPresentPass();

    [[nodiscard]] bool isRunning() const { return running_.load(std::memory_order_relaxed); }

    void assertInRenderThread(const char* msg = "");

  private:
    friend class Renderer;
    FrameRenderer() = default;

    void init();
    void shutdown();
    void initFramesData();

    void stopRun();
    void runLoop(std::stop_token st);
    Result runFrame();
    void runGC();

    Result beginFrame();
    void endFrame(ImageRef frame_image);
    void defaultPresentPass(CommandBuffer& cmd, Image& src, Image& swapchain);

    void recreateNextFrameImageAvailableSemaphore();
    Expected<u32> acquireNextImage();

    Result createSwapchain();

    void logSwapchainInfo();

    FrameData& getCurrentFrame() {
        assertInFrame();
        return frames_.at(current_frame_);
    }
    FrameData& getNextFrame() { return frames_.at(next_frame_); }

  private:
    vk::SwapchainKHR swapchain_{};
    vec2u swapchain_extent_{};
    vk::SurfaceFormatKHR surface_format_ = {};
    vk::ImageUsageFlags swapchain_usage_ = vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eColorAttachment;
    std::vector<ImageHnd> swapchain_images_{};
    std::vector<vk::Semaphore> swapchain_image_semaphores_{};
    vk::PresentModeKHR present_mode_ = vk::PresentModeKHR::eFifo;
    ImageRef current_swapchain_image_ = nullptr;
    u32 current_swapchain_image_idx_ = max<u32>();
    CommandBuffer current_primary_cmd_{};
    bool swapchain_visible_ = false;
    bool iconified_ = false;

    vk::ClearColorValue default_clear_color_ = toVkColor(Color::ZERO);

    std::array<FrameData, 2> frames_;
    usize current_frame_ = NO_FRAME;
    usize next_frame_ = 0;
    usize frames_finished_ = 0;

    usize min_host_visible_buffer_size_ = 256UL * 1024;

    std::atomic<bool> swapchain_dirty_ = true;

    std::mutex gc_mutex_;
    std::vector<std::move_only_function<void(void)>> gc_;

    std::mutex call_on_next_frame_mutex_;
    std::vector<std::move_only_function<void(void)>> call_on_next_frame_;

    PresentPassFn present_pass_;

    std::shared_ptr<PerfTrack> gpu_times_ = PerfTrack::create(ThreadRole::OTHER, "gpu");

    std::jthread run_thread_{};
    std::atomic<bool> running_{false};
    std::atomic<bool> pause_requested_{false};
    std::atomic<bool> paused_{false};
    std::mutex pause_mutex_;
    std::condition_variable pause_cv_;

    CVar<PresentMode> present_mode_cvar_{"renderer.present_mode", PresentMode::FIFO, "fifo (vsync), mailbox or immediate", {.saved = true}};
    CVar<bool> triple_buffer_cvar_{"renderer.triple_buffer", true, "Three swapchain images instead of two", {.saved = true}};
    CVar<u32> target_fps_{"renderer.target_fps", 0, "0 is unlimited", {.saved = true}};

    window::ev::ResizeL window_resize_listener_;
    window::ev::CloseL window_close_listener_;
};
}  // namespace mle
