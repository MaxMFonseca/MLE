#pragma once

#include <atomic>
#include <semaphore>
#include <thread>

#include "mle/core/Service.h"
#include "mle/gpu/Vulkan.h"

namespace mle {
/// Draws the window on a thread of its own: one color, until there is more to see.
class Renderer final {
    MLE_SERVICE(Renderer)

  public:
    void init();
    void shutdown();

  private:
    void makeSurface();
    void run();

  private:
    std::thread thread_;
    std::binary_semaphore stop_{0};
    std::binary_semaphore ended_{0};
    std::atomic<VkSurfaceKHR> surface_ = nullptr;  // On its way from the main thread to the render thread
};
}  // namespace mle
