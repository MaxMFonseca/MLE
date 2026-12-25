#pragma once

#include <functional>
#include <mutex>
#include <utility>
#include <vector>

#include "mle/core/Jobs.h"

namespace mle::assets {
/// Jobs for loading, which all have to be over before what they use goes. Any thread.
class JobList final {
  public:
    MLE_NO_COPY_MOVE(JobList)
    JobList() = default;
    ~JobList() = default;

    void run(JobPrio prio, std::move_only_function<void()> fn);
    /// Until none is left, also none of those that they have started meanwhile.
    void wait();

  private:
    std::mutex mutex_;
    std::vector<JobHnd> jobs_;
};
}  // namespace mle::assets
