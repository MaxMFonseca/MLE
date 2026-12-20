#pragma once

#include "Params.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// What light, air and picture are like, from the numbers of the panel. Each scene has its own first values for them.
struct Mood {
    Daylight day{};
    Fog fog{};
    Grading grading{};
    f32 exposure = 1.0F;
    f32 blur = 0.0F;
    f32 edge = NO_EDGE;  ///< Radius of what can be seen around the player

    static constexpr f32 NO_EDGE = 80.0F;

    /// Of the sun and the sky at this hour. It is night from 18 to 6, and then the moon shines.
    [[nodiscard]] static Mood at(Params::Sun& sun);
    [[nodiscard]] static Mood of(Params& params);

    void show(SceneView& view, vec2f player) const;
};
}  // namespace showcase
