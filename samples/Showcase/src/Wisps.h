#pragma once

#include <string>
#include <vector>

#include "Params.h"
#include "Place.h"
#include "mle/effects/Effects.h"
#include "mle/scene/Moving.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// Small cold lights that drift over the ground and never let anybody get close.
class Wisps final {
  public:
    /// The effects have to stay for as long as this.
    Wisps(const Place& place, Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const;
    void step(f32 dt, vec2f player, Params::Night& params);
    void show(SceneView& view, Params::Night& params) const;

  private:
    struct One {
        Moving<vec3f> pos{};
        vec3f speed{0.0F};
        f32 seconds = 0.0F;  // On its way
        EffectHnd trail{};
    };
    /// Where it would be if there was nobody
    [[nodiscard]] vec3f wayOf(usize number, f32 seconds) const;

  private:
    Effects* effects_;
    vec2f middle_;
    vec2f reach_;
    ModelHnd ball_;
    std::vector<One> all_;
    Color color_{};  // Of the trails
};
}  // namespace showcase
