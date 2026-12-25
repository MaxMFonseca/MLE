#pragma once

#include <mutex>

#include "Vulkan.h"
#include "mle/utils/File.h"
#include "mle/utils/Utils.h"

namespace mle {
/// What the driver has made of our shaders. It is in a file until the next start, so that every shader is only compiled once on a computer.
class PipelineCache final {
  public:
    MLE_NO_COPY_MOVE(PipelineCache)

    /// Reads the file. One that is damaged, or was made with another card or driver, counts as if it was not there.
    explicit PipelineCache(Path file);
    ~PipelineCache();

    [[nodiscard]] vk::PipelineCache vk() const { return cache_; }
    /// Writes the file when there is something new. Any thread, but it takes a moment.
    void save();

  private:
    Path file_;
    vk::PipelineCache cache_;  // Nothing when the driver cannot make one. Then pipelines only take longer.

    std::mutex mutex_;
    usize saved_bytes_ = 0;  // A cache only grows.
};
}  // namespace mle
