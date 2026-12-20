#pragma once

#include <atomic>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "SoundFile.h"

namespace mle::audio {
/// Music that is read while it plays, with a second or more of it waiting in memory. Several files are its stems: they are read together and can
/// never drift apart. What cannot be read is silence, so the rest still comes at the right time.
///
/// Times count frames from the start of the file and go on through loops. Three threads work with it: one opens and closes it, one reads the files,
/// one plays.
class Stream final {
  public:
    MLE_NO_COPY_MOVE(Stream)

    struct CreateInfo {
        std::vector<std::string> files;  ///< Each is a stem. All need the same rate, length, loop and number of channels. Or one file, with or without stems.
        bool loop = false;               ///< Goes round between the loop points of the file.
        u64 start = 0;                   ///< The first frame.
    };
    using CI = CreateInfo;

    explicit Stream(CI ci);
    ~Stream() = default;

    /// Null until the files are open. Any thread.
    [[nodiscard]] const SoundInfo* info() const { return state_.load(std::memory_order_acquire) == State::OPEN ? &info_ : nullptr; }
    /// The files cannot be used, the log says why. Any thread.
    [[nodiscard]] bool failed() const { return state_.load(std::memory_order_acquire) == State::FAILED; }

    // For the thread that plays.
    [[nodiscard]] bool loops() const { return ci_.loop; }
    [[nodiscard]] u64 start() const { return ci_.start; }
    /// Everything before this time has been read. Once it is complete, nothing comes after that.
    [[nodiscard]] u64 end() const { return end_.load(std::memory_order_acquire); }
    [[nodiscard]] bool complete() const { return complete_.load(std::memory_order_acquire); }
    /// Samples from this time on, as many as are next to each other. Only between what was released and end().
    [[nodiscard]] std::span<const i16> samples(u64 time) const;
    /// Frames before this time are not needed any more.
    void release(u64 time) { released_.store(time, std::memory_order_release); }

  private:
    friend class Streams;
    friend struct StreamCloser;
    enum class State : u8 { OPENING, OPEN, FAILED };

    /// Opens the files, or reads one part if there is room for it. Returns false when there was nothing to do. For the thread that reads.
    bool fill(const OpenFn& open);
    bool openFiles(const OpenFn& open);

  private:
    CI ci_;
    std::vector<SoundFileHnd> files_;
    SoundInfo info_;
    std::vector<i16> part_;

    std::vector<i16> ring_;
    std::atomic<u64> end_ = 0;
    std::atomic<u64> released_ = 0;
    std::atomic<bool> complete_ = false;
    std::atomic<bool> closed_ = false;
    std::atomic<State> state_ = State::OPENING;
};

/// Gives the stream back to its Streams, which have to live longer.
struct StreamCloser {
    void operator()(Stream* stream) const { stream->closed_.store(true, std::memory_order_release); }
};
using StreamHnd = std::unique_ptr<Stream, StreamCloser>;
}  // namespace mle::audio
