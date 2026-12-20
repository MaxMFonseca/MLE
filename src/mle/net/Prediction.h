#pragma once

#include <deque>
#include <functional>
#include <utility>

#include "mle/math/Types.h"

namespace mle {
/// The character of the player at this computer. Every step happens here at once, and the server says later what has really come out. Then this one
/// begins from there again, with all inputs that the server did not have yet. When both have the same rules, nobody sees anything of it.
///
/// Prediction<Witch, Input> own{[&](Witch& witch, const Input& input) { walk(witch, input, walls); }, start};
/// const u32 number = own.step(input);  // In every step, and send recent() to the server.
/// own.confirm(number, witch);          // When it has answered
template <typename State, typename Input>
class Prediction final {
  public:
    struct Numbered {
        u32 number = 0;  ///< From 1, one more for each step
        Input input{};
    };

    using StepFn = std::function<void(State& state, const Input& input)>;

    explicit Prediction(StepFn step, State start = {}) :
        step_(std::move(step)),
        state_(std::move(start)) {}

    /// Returns the number of this input.
    u32 step(const Input& input) {
        error_ *= FADE;
        step_(state_, input);
        waiting_.push_back({.number = ++last_, .input = input});
        if (waiting_.size() > MOST) {
            waiting_.pop_front();
        }
        return last_;
    }
    /// The server has come to this state after the input with this number.
    void confirm(u32 number, State state) {
        if (number < confirmed_ || number > last_) {
            return;  // An old message
        }
        confirmed_ = number;
        const vec2f shown = pos();
        state_ = std::move(state);
        std::erase_if(waiting_, [&](const Numbered& one) { return one.number <= number; });
        for (const Numbered& one : waiting_) {
            step_(state_, one.input);
        }
        error_ = shown - state_.pos;
        // A server in the same program is always right, and a long way is a jump and no walk.
        if (waiting_.empty() || glm::length(error_) > JUMP) {
            error_ = {};
        }
    }

    [[nodiscard]] const State& state() const { return state_; }
    /// Where to show it: on the way to state().pos after a correction, which takes a tenth of a second
    [[nodiscard]] vec2f pos() const { return state_.pos + error_; }
    /// The inputs that the server has not confirmed yet, the newest one last. A message has some of them, so one that gets lost does not matter.
    [[nodiscard]] const std::deque<Numbered>& waiting() const { return waiting_; }

  private:
    static constexpr usize MOST = 240;  // Four seconds. Whoever hears nothing for longer has other problems.
    static constexpr f32 FADE = 0.65F;  // In each step
    static constexpr f32 JUMP = 1.0F;

    StepFn step_;
    State state_;
    std::deque<Numbered> waiting_;
    vec2f error_{0.0F};
    u32 last_ = 0;
    u32 confirmed_ = 0;
};
}  // namespace mle
