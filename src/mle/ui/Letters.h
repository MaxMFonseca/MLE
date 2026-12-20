#pragma once

#include <unordered_map>
#include <utility>
#include <vector>

#include "Fonts.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {

/// Where the distance field of each letter is in one picture, which all sizes share. See Fonts::field().
class Letters final {
  public:
    MLE_NO_COPY_MOVE(Letters)
    Letters() = default;

    static constexpr u32 SIZE = 2048;  ///< Of the picture, enough for about 1200 letters

    struct Place {
        vec4f uv{0.0F};
        // For a font size of 1, from the foot of the letter at its left edge
        vec2f begin{0.0F};
        vec2f end{0.0F};
    };
    /// nullptr when nothing is seen of it, like of a space. A letter that is new gets a place, and somebody has to fill it.
    [[nodiscard]] const Place* find(const Fonts& fonts, u16 face, u32 glyph);

    struct New {
        Fonts::Field field;
        vec2u corner{0};  ///< In the picture
    };
    /// Those since the last call
    [[nodiscard]] std::vector<New> takeNew() { return std::exchange(new_, {}); }
    /// Fonts have other letters now. The old places stay as they are, because a picture on its way may show them.
    void forget() { places_.clear(); }

  private:
    std::unordered_map<u64, Place> places_;
    std::vector<New> new_;
    vec2u next_{0};   // In the row that is being filled
    u32 height_ = 0;  // Of this row
    bool is_full_ = false;
};
}  // namespace mle::ui
