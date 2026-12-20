#pragma once

#include <vector>

#include "Place.h"
#include "mle/game/Crowd.h"
#include "mle/math/Heightfield.h"
#include "mle/scene/LiveMesh.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// The rock of a cave without a roof, from the hills of its place. Nobody gets up its walls.
class Cavern final {
  public:
    explicit Cavern(const Place& place);

    void show(SceneView& view) const;
    void addObstacles(std::vector<CircleBody>& bodies) const;
    [[nodiscard]] const Heightfield& field() const { return field_; }

  private:
    [[nodiscard]] LiveMeshPtr piece(vec2i first) const;
    [[nodiscard]] LiveMeshPtr darkness() const;

    MaterialHnd rock_;
    i32 cells_ = 0;  // On each side
    Heightfield field_;
    std::vector<LiveMeshPtr> pieces_;
    LiveMeshPtr dark_;  // Behind and above the rock. From outside nobody sees it.
    std::vector<vec2f> walls_;
};
}  // namespace showcase
