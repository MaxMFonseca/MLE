#pragma once

#include <memory>
#include <vector>

#include "EffectLook.h"
#include "mle/math/Types.h"

namespace mle {
/// How a particle was born. Where it is at any time comes from a formula, so slow motion and pictures between two steps are exact.
struct Particle {
    vec3f pos{0.0F};
    vec3f vel{0.0F};
    f32 age = 0.0F;  ///< Seconds. Below 0 it is not born yet.
    f32 life = 1.0F;
    f32 size = 1.0F;  ///< Times the size and the gravity of its part
    f32 turn = 0.0F;  ///< Radians
    f32 spin = 0.0F;
    f32 importance = 1.0F;
    vec3f color{1.0F};                 ///< Linear
    const EffectPart* part = nullptr;  ///< One of ParticlesView::looks has it.

    struct Moment {
        vec3f pos{0.0F};
        vec3f vel{0.0F};
    };
    [[nodiscard]] Moment at(f32 seconds) const;
};

/// All particles of a world, for a picture
struct ParticlesView {
    std::vector<Particle> alive;
    std::vector<std::shared_ptr<const EffectLook>> looks;
    f32 dt = 0.0F;  ///< Of the last step. Pictures show the time between it and the one before.
};
}  // namespace mle
