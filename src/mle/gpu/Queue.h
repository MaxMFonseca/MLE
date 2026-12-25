#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Types.h"
#include "Vulkan.h"

namespace mle {
/// A queue of the graphics card. Any thread may use it.
class GpuQueue final {
  public:
    MLE_NO_COPY_MOVE(GpuQueue)

    GpuQueue(vk::Device device, QueueId id, u32 family);
    ~GpuQueue();

    /// A command buffer that is open for recording. submit() closes it and takes it back.
    /// Each has a pool of its own, so several threads can record at the same time.
    [[nodiscard]] vk::CommandBuffer begin(const std::string& name);

    struct Work {
        std::span<const vk::CommandBuffer> cmds{};          ///< From begin(). They run in this order.
        std::span<const GpuPoint> after{};                  ///< Starts when these are over.
        std::span<const vk::SemaphoreSubmitInfo> wait{};    ///< More to wait for, like the next picture of the window.
        std::span<const vk::SemaphoreSubmitInfo> signal{};  ///< Told when the work is done, for showing the picture.
    };
    /// The point is over when this work is done, and everything that was submitted before it. The only error is DEVICE_LOST.
    Expected<GpuPoint> submit(const Work& work);

    [[nodiscard]] bool done(u64 value);
    Result wait(u64 value, std::chrono::nanoseconds timeout);

    /// Calls f(vk::Queue) while no other thread uses the queue. For presenting.
    template <typename F>
    auto locked(F&& f) {
        std::scoped_lock lock(mutex_);
        return std::forward<F>(f)(queue_);
    }

  private:
    struct Recorder {
        vk::CommandPool pool;
        vk::CommandBuffer cmd;
        u64 value = 0;  // It can be used again when this is over.
    };
    static constexpr u64 RECORDING = max<u64>();

  private:
    vk::Device device_;
    QueueId id_;
    u32 family_;
    vk::Queue queue_;
    vk::Semaphore timeline_;
    std::atomic<u64> done_ = 0;  // Newest value we know to be over

    std::mutex mutex_;  // For the queue and everything below
    u64 last_ = 0;      // Newest value of a submit
    std::vector<Recorder> recorders_;
    std::vector<vk::CommandBufferSubmitInfo> cmds_;
    std::vector<vk::SemaphoreSubmitInfo> waits_;
    std::vector<vk::SemaphoreSubmitInfo> signals_;
};
}  // namespace mle
