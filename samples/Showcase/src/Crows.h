#pragma once

#include <string>
#include <vector>

#include "Place.h"
#include "mle/scene/Moving.h"
#include "mle/scene/Scene.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// They sit on the perches of a place, fly away when somebody comes, and come back when he is gone.
class Crows final {
  public:
    explicit Crows(const Place& place);

    [[nodiscard]] std::vector<std::string> assets() const;
    void step(f32 dt, vec2f player);
    /// All at once
    void scare();
    void show(SceneView& view) const;

    [[nodiscard]] usize sitting() const;

  private:
    enum class Does : u8 { SITS, LEAVES, IS_AWAY, COMES };
    struct One {
        vec3f perch{};
        f32 angle = 0.0F;
        Does does = Does::SITS;
        f32 seconds = 0.0F;  // On its way, or until it does something else
        vec2f away{0.0F, 1.0F};
        Moving<cook::Transform> place{};
    };

    void leave(One& one, vec2f from);
    [[nodiscard]] static cook::Transform placeOf(const One& one);

  private:
    ModelHnd sits_;
    ModelHnd up_;
    ModelHnd down_;
    RNG rng_{5};
    std::vector<One> all_;
};
}  // namespace showcase
