#pragma once

#include "mle/utils/Types.h"

namespace mle {
/// What a driver says when it has to make, give or show a picture of a window
enum class PictureAnswer : u8 {
    OK,
    SUBOPTIMAL,   ///< It works, but new pictures would fit the window better.
    OUT_OF_DATE,  ///< The window needs new pictures. These do not work any more.
    NOT_NOW,      ///< Maybe later: the window has no size, or all pictures are still in use.
};

/// Decides when a window gets new pictures, and whether a frame has one to draw into. It never gives up: whatever a driver says, the next
/// frame tries again. Knows nothing of Vulkan, so tests can play every driver.
class PictureFlow final {
  public:
    /// The window or a setting has changed. The next frame begins with new pictures.
    void renew() { is_old_ = true; }

    /// At the start of a frame. build() makes new pictures and acquire() takes one of them, and both return a PictureAnswer.
    /// False: this frame has none, and end() must not follow.
    template <typename Build, typename Acquire>
    [[nodiscard]] bool begin(const Build& build, const Acquire& acquire) {
        constexpr u32 TRIES = 3;  // While somebody pulls at the window, new pictures can be out of date at once.
        for (u32 i = 0; i < TRIES; ++i) {
            if (is_old_ && build() != PictureAnswer::OK) {
                return false;
            }
            const auto answer = acquire();
            is_old_ = answer == PictureAnswer::OUT_OF_DATE;
            if (!is_old_) {
                fits_ = answer == PictureAnswer::OK;
                return answer != PictureAnswer::NOT_NOW;
            }
        }
        return false;
    }

    /// At the end of a frame that has a picture. present() shows it, and it is gone then, whatever the answer is.
    template <typename Present>
    void end(const Present& present) {
        const auto answer = present();
        if (answer == PictureAnswer::OUT_OF_DATE) {
            is_old_ = true;
            return;
        }
        if (fits_ && answer == PictureAnswer::OK) {
            patience_ -= patience_ > 0 ? 1 : 0;
            return;
        }
        // Some drivers go on saying SUBOPTIMAL whatever they get, some of them only a few frames later. New pictures again and again would be far
        // worse than that.
        constexpr u32 FRAMES = 100;
        is_old_ = is_old_ || patience_ == 0;
        patience_ = FRAMES;
    }

  private:
    bool is_old_ = true;  // There are no pictures yet, or they do not fit.
    bool fits_ = false;   // acquire() has not said SUBOPTIMAL in this frame.
    u32 patience_ = 0;    // So many frames without SUBOPTIMAL have to follow before it means new pictures again.
};
}  // namespace mle
