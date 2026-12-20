#pragma once

#include <string>
#include <vector>

#include "Cavern.h"
#include "Crystals.h"
#include "Glimmer.h"
#include "Heart.h"
#include "Lake.h"
#include "Stage.h"

namespace showcase {
/// A cave without a single lamp. Crystals, mushrooms, fireflies and the water of the lake are all the light that there is.
class Cave final : public Stage {
  public:
    Cave(const Place& place, Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const override;
    void touch(const Hand& hand) override;
    [[nodiscard]] const Heightfield* ground() const override { return &cavern_.field(); }
    void addObstacles(std::vector<CircleBody>& bodies) const override;
    void step(f32 dt, vec2f player, f32 radius, Params& params) override;
    void show(SceneView& view, vec2f player, Params& params) const override;
    void act(Act what, Params& params) override;
    void perform(Params& params) override;
    void tell(lua::TableWriter& w) const override;

  private:
    Cavern cavern_;
    Heart heart_;
    Lake lake_;
    Crystals crystals_;
    Glimmer glimmer_;
    Hand hand_;
    bool grows_ = false;  // In the next step
    bool breaks_ = false;
    f32 size_ = 1.0F;
};
}  // namespace showcase
