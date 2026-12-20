#pragma once

#include <string>
#include <vector>

#include "Land.h"
#include "Params.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// They sail around over an island by day, and sit on the beach or on the water in the night.
class Gulls final {
  public:
    Gulls();

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// `hour`: time of the day
    void step(f32 dt, f32 hour, const Land& land, Params::Village& params);
    void show(SceneView& view) const;

  private:
    struct One {
        // Its circle
        vec2f center{};
        f32 radius = 8.0F;
        f32 height = 9.0F;
        f32 speed = 5.0F;  // Meters per second. Below 0: the other way around
        f32 angle = 0.0F;
        vec2f seat{};
        f32 tired = 0.0F;  // Seconds that it sits down later than others
        f32 sits = 0.0F;   // 1: it does
        f32 beats = 0.0F;  // Of the wings
        f32 until_call = 0.0F;
        Moving<cook::Transform> place{};
    };

    void add();

  private:
    ModelHnd sits_;
    ModelHnd up_;
    ModelHnd flat_;
    ModelHnd down_;
    std::vector<One> all_;
    f32 since_dusk_ = 100.0F;  // Seconds
    f32 since_dawn_ = 100.0F;
    RNG rng_{4};
};
}  // namespace showcase
