#pragma once

#include <string>
#include <vector>

#include "Heart.h"
#include "Params.h"
#include "Place.h"
#include "mle/math/Heightfield.h"
#include "mle/scene/Moving.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// Small light that is shy: mushrooms and fireflies go dark when somebody comes close, and light up again behind them.
class Glimmer final {
  public:
    Glimmer(const Place& place, const Heightfield& ground);

    [[nodiscard]] std::vector<std::string> assets() const;
    void step(f32 dt, const Heightfield& ground, vec2f player, const Heart& heart, Params::Cave& params);
    void show(SceneView& view, Params::Cave& params) const;

  private:
    struct Light {
        Moving<f32> now{};  // From 0 to a bit more than 1
        f32 joy = 0.0F;     // For a moment after somebody has gone

        void step(f32 dt, vec2f pos, vec2f player, f32 shy, const Heart& heart);
    };
    struct Mushroom {
        ModelHnd model;
        cook::Transform place{};
        Color color{};
        Light light{};
    };
    struct Fly {
        Moving<vec3f> pos{};
        f32 seconds = 0.0F;
        Light light{};
    };
    [[nodiscard]] vec2f wayOf(usize number, f32 seconds) const;

  private:
    vec2f middle_;
    vec2f reach_;
    ModelHnd ball_;
    std::vector<Mushroom> mushrooms_;
    std::vector<Fly> flies_;
};
}  // namespace showcase
