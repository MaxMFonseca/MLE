#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <vector>

#include "Mixer.h"

struct ma_context;  // NOLINT(readability-identifier-naming)
struct ma_device;   // NOLINT(readability-identifier-naming)

namespace mle::audio {
/// Plays a mixer on the sound card that the system prefers. When there is none, or when it is unplugged, a silent one takes its place: so the music
/// goes on, and everything can be heard again as soon as there is a card. No game has to know about it.
///
/// One thread does everything with it. The mixer renders on a thread of the system, and never on two at a time.
class Device final {
  public:
    MLE_NO_COPY_MOVE(Device)
    using Clock = std::chrono::steady_clock;

    explicit Device(Mixer& mixer);
    ~Device();

    /// Call this many times per second. It can take a while when a card is opened.
    void update(Clock::time_point now);

    [[nodiscard]] bool isSilent() const { return silent_; }

  private:
    struct Closer {
        void operator()(ma_context* context) const;
        void operator()(ma_device* device) const;
    };

    bool open(i32 backend);
    void close();

  private:
    Mixer& mixer_;
    std::vector<i32> backends_;  // Of miniaudio, the best one first.
    std::unique_ptr<ma_context, Closer> context_;
    std::unique_ptr<ma_device, Closer> device_;
    std::atomic<u32> calls_ = 0;  // How often the device wanted sound since the last update().
    Clock::time_point last_call_{};
    Clock::time_point next_try_{};
    bool silent_ = true;
};
}  // namespace mle::audio
