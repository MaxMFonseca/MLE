#pragma once

#include <chrono>
#include <functional>
#include <span>
#include <string_view>
#include <utility>

#include "TestUtils.h"
#include "mle/gpu/Gpu.h"

// Main.cpp starts one Gpu for all tests, and each message of the validation layer fails the running test.
// The thread of the tests plays the render thread.

/// For waits that have to end well. A slow computer is no mistake, and CTest stops a test that hangs.
constexpr auto FOREVER = 1h;

/// For a mistake on purpose: it has made this message, and no other. The id can be a part of the whole one.
void expectMessage(std::string_view id);

/// Stops the Gpu of all tests until the end of the scope, so a test can start one of its own.
class WithoutGpu final {
  public:
    MLE_NO_COPY_MOVE(WithoutGpu)
    WithoutGpu();
    ~WithoutGpu();
};

/// A whole frame. record(frame) runs between beginFrame() and endFrame().
template <typename F>
GpuPoint runFrame(F&& record, std::span<const vk::SemaphoreSubmitInfo> wait = {}) {
    check(Gpu::i().beginFrame(FOREVER));
    std::forward<F>(record)(Gpu::i().frame());
    return unwrap(Gpu::i().endFrame(wait));
}
/// So many empty frames that everything that was destroyed before is really gone.
void runFrames();
/// Until the card has all uploads in its queues. waitUploads() also waits until it has done them.
void waitForSubmits();

/// Keeps the card from beginning a frame that waits for it.
class Brake final {
  public:
    MLE_NO_COPY_MOVE(Brake)
    Brake();
    ~Brake();

    [[nodiscard]] vk::SemaphoreSubmitInfo wait() const { return {.semaphore = semaphore_, .value = 1, .stageMask = vk::PipelineStageFlagBits2::eAllCommands}; }
    void release();

  private:
    vk::Semaphore semaphore_;
    bool released_ = false;
};

/// Calls f before each submit, on the thread that submits. The driver only gets the work when f returns eSuccess.
class OnSubmit final {
  public:
    MLE_NO_COPY_MOVE(OnSubmit)
    explicit OnSubmit(std::function<vk::Result(const vk::SubmitInfo2&)> f);
    ~OnSubmit();
};

/// Bytes that look random. The same seed always gives the same ones, and other seeds give others.
std::span<const u8> testBytes(u64 seed, u64 size);
/// The same for a whole image. In a D32F all values are from 0 to 1, because Vulkan wants that.
Bytes testPixels(u64 seed, const ImageCI& ci);

bool same(std::span<const u8> a, std::span<const u8> b);
void expectBytes(const Buffer& buffer, std::span<const u8> bytes);
/// All mips and layers
void expectPixels(const Image& image, std::span<const u8> pixels);

/// Copies between buffers with nothing around it, like somebody who forgets the barriers.
void copy(vk::CommandBuffer cmd, vk::Buffer from, u64 from_offset, vk::Buffer to, u64 to_offset, u64 size);
/// Everything before it has to be finished before anything after it, on the CPU too.
void barrier(vk::CommandBuffer cmd);
/// Draws one color over the first mip and layer. After that the image has the layout for drawing.
void clear(vk::CommandBuffer cmd, const Image& image);
