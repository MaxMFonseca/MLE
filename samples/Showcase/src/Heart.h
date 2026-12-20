#pragma once

#include "mle/math/Types2D.h"

namespace showcase {
using namespace mle;

/// What the giant crystal in the lake does to all light of the cave when somebody touches it: it goes out, and then it comes back from the middle outward.
class Heart final {
  public:
    explicit Heart(vec2f pos) :
        pos_(pos) {}

    [[nodiscard]] vec2f pos() const { return pos_; }
    /// Not again before everything is bright.
    bool touch();
    void step(f32 dt);

    /// From 0 to 1: how much of the light is there
    [[nodiscard]] f32 light(vec2f place) const;
    /// From 0 to 1: for a moment there is more, when the light has just come back.
    [[nodiscard]] f32 flash(vec2f place) const;
    /// Whether the light comes back there in this step
    [[nodiscard]] bool returns(vec2f place) const;
    [[nodiscard]] bool rests() const { return since_ >= END; }

  private:
    static constexpr f32 END = 9.0F;  // Seconds

    /// Seconds since the light has come back. Below 0: until then
    [[nodiscard]] f32 back(vec2f place) const;

    vec2f pos_;
    f32 since_ = END;
    f32 dt_ = 0.0F;
};
}  // namespace showcase
