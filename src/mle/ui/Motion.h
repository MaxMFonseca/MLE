#pragma once

#include <limits>
#include <utility>

#include "Spec.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"

namespace mle::ui {
/// Brings these keys so far towards the other look: 0 changes nothing, 1 takes them over. Colors are mixed as their numbers.
void mix(Look& look, const Look& other, LookKeyFlags keys, f32 amount);

/// What moves by itself at an element: its keys `transition`, `glide`, `enter`, `exit`, `flash`, `loop` and `typed`. Everything follows from the
/// seconds since it began, so it is at the same place at the same time however many updates there are.
class Motion final {
  public:
    /// was_seen: the element is older than this, so that its first `flash` is a new one.
    explicit Motion(bool was_seen) :
        was_seen_(was_seen) {}

    /// Whether an element with this table needs one
    [[nodiscard]] static bool isNeededFor(const Spec& spec);

    /// Goes on by dt seconds, and returns how the element looks then. look: what the table and the states say. place: in its parent
    Look step(const Spec& spec, const Look& look, vec2f place, bool is_leaving, f32 dt);

    [[nodiscard]] vec2f place() const { return place_; }
    [[nodiscard]] u32 letters() const { return letters_; }  ///< So many of its letters are there.
    void typeAgain() { typed_ = 0.0F; }
    /// True once when the last letter of a text has come.
    [[nodiscard]] bool takeTyped() { return std::exchange(has_typed_, false); }

    [[nodiscard]] bool isMoving() const { return is_moving_; }      ///< It goes on in the next update. A `loop` does not count.
    [[nodiscard]] bool isEntering() const { return is_entering_; }  ///< Its `enter` is not over.
    [[nodiscard]] bool isLeaving() const { return left_ > 0.0F; }   ///< Its `exit` has begun.
    [[nodiscard]] bool hasLeft() const { return has_left_; }        ///< Its `exit` is over.

  private:
    static constexpr f32 OVER = std::numeric_limits<f32>::infinity();

    /// Another dt seconds have passed since then. Returns how far that is on the way of so many seconds, fast at first.
    f32 advance(f32& seconds, f32 all, f32 dt);
    void follow(const Spec& spec, Look& look, f32 dt);
    void glide(const Spec& spec, vec2f place, f32 dt);
    void type(const Spec& spec, f32 dt);

  private:
    bool was_seen_ = false;
    bool has_begun_ = false;
    bool is_moving_ = false;
    bool is_entering_ = true;
    bool has_left_ = false;
    bool has_typed_ = false;

    Look goal_{};  // Of `transition`: the last look without movement
    Look from_{};  // What was seen when it changed
    Look now_{};
    vec2f place_goal_{0.0F};  // The same for `glide`
    vec2f place_from_{0.0F};
    vec2f place_{0.0F};

    // Seconds since these began
    f32 changed_ = OVER;
    f32 moved_ = OVER;
    f32 entered_ = 0.0F;
    f32 left_ = 0.0F;
    f32 flashed_ = OVER;
    f32 swayed_ = 0.0F;
    f32 typed_ = 0.0F;

    u64 flash_on_ = 0;
    u32 letters_ = 0;
};
}  // namespace mle::ui
