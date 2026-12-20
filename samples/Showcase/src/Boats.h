#pragma once

#include <string>
#include <vector>

#include "Land.h"
#include "Params.h"
#include "mle/game/Paths.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// Boats that sail around an island, wherever the sea is deep enough. When somebody pulls land up below one of them, it looks for deeper water.
class Boats final {
  public:
    Boats();

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// `hour`: time of the day. After the one of the land
    void step(f32 dt, f64 seconds, f32 hour, const Land& land, Params::Village& params);
    void show(SceneView& view) const;

  private:
    struct One {
        vec2f pos{};
        f32 angle = 0.0F;
        f32 speed = 0.0F;
        f32 since = 0.0F;  // Seconds on this way
        std::vector<vec2f> way{};
        usize corner = 0;
        Moving<cook::Transform> place{};
    };

    [[nodiscard]] static bool isDeep(vec2f pos, const Heightfield& field);
    void sail(f32 dt, One& one, const Heightfield& field);
    void choose(One& one);
    void add(const Heightfield& field);

  private:
    ModelHnd boat_;
    PathGrid water_;
    std::vector<One> all_;
    f32 light_ = 0.0F;  // Of their lamps
    bool has_begun_ = false;
    RNG rng_{12};
};
}  // namespace showcase
