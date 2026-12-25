#pragma once

#include "mle/shaders/finish.h"
#include "mle/utils/Color.h"

namespace mle {
/// The mood of a picture, for Finish::develop(). At first it is neutral, with a little bloom.
struct Grading {
    f32 bloom = 0.04F;             ///< This part of all light goes to its surroundings, so only bright things are seen to glow. 0: none
    f32 bloom_size = 0.7F;         ///< From 0, which stays close, to 1, which goes over the whole picture
    f32 temperature = 0.0F;        ///< From -1, which is cold, to 1, which is warm
    f32 contrast = 1.0F;           ///< Middle grey, black and white stay as they are.
    f32 saturation = 1.0F;         ///< 0 has no colors.
    Color shadows = Color::WHITE;  ///< Dark colors are multiplied with this,
    Color lights = Color::WHITE;   ///< and bright ones with that.
    f32 vignette = 0.0F;           ///< From 0 to 1: how much darker it gets in the corners

    /// a when t is 0, and b when it is 1, to go from one zone or mood to the next one
    [[nodiscard]] static Grading mix(const Grading& a, const Grading& b, f32 t);

    /// Numbers that make no sense count as neutral.
    [[nodiscard]] GradingPC table() const;
};
}  // namespace mle
