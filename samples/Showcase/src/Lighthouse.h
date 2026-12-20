#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Land.h"
#include "Params.h"
#include "Place.h"

namespace showcase {
/// One strong lamp in a case with two slits. The case turns, and its shadow leaves two beams of light that sweep over land, sea and mist.
class Lighthouse final {
  public:
    /// Without a thing of this role there is none.
    explicit Lighthouse(const Place& place);

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// `hour`: time of the day. After the one of the land
    void step(f32 dt, f32 hour, const Land& land, Params::Village& params);
    void show(SceneView& view, Params::Village& params) const;

    /// From 0 to 1
    [[nodiscard]] f32 light() const { return light_.now; }

  private:
    [[nodiscard]] Moving<cook::Transform> at(vec3f place, bool turns) const;

  private:
    std::optional<cook::Transform> base_;
    ModelHnd tower_;
    ModelHnd case_;
    ModelHnd lens_;
    LiveMeshPtr beam_;
    Moving<f32> lift_{};
    Moving<f32> turn_{};  // Radians
    Moving<f32> light_{0.0F};
    bool has_begun_ = false;
};
}  // namespace showcase
