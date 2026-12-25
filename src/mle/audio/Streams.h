#pragma once

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

#include "Stream.h"

namespace mle::audio {
/// Reads the files of all streams, on a thread that calls fill() again and again.
class Streams final {
  public:
    MLE_NO_COPY_MOVE(Streams)

    explicit Streams(OpenFn open) :
        open_(std::move(open)) {}
    ~Streams() = default;

    /// Returns at once. The files are opened by the next fill(). For any thread.
    [[nodiscard]] StreamHnd open(Stream::CI ci);

    /// Reads a small part for every stream that has room for it. Returns false when none has.
    bool fill();
    /// Sleeps until somebody opens a stream, but not longer than this.
    void wait(std::chrono::milliseconds time);

  private:
    OpenFn open_;
    std::vector<std::unique_ptr<Stream>> streams_;  // Only for the thread that reads.

    std::mutex mutex_;
    std::condition_variable cv_;
    std::vector<std::unique_ptr<Stream>> new_streams_;
};
}  // namespace mle::audio
