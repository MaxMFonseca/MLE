#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Boats.h"
#include "Brush.h"
#include "Gulls.h"
#include "Houses.h"
#include "Land.h"
#include "Lighthouse.h"
#include "Sky.h"
#include "Stage.h"
#include "Villagers.h"
#include "Woods.h"
#include "mle/audio/VoiceHnd.h"

namespace showcase {
/// An island with a village. Its land can be pulled up and dug away, and everything on it goes with it.
class Island final : public Stage {
  public:
    Island(const Place& place, Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const override;
    void touch(const Hand& hand) override { hand_ = hand; }
    [[nodiscard]] const Heightfield* ground() const override { return &land_.field(); }
    void addObstacles(std::vector<CircleBody>& bodies) const override { woods_.addTrunks(bodies); }
    void step(f32 dt, vec2f player, f32 radius, Params& params) override;
    [[nodiscard]] std::optional<bool> firesTurn() override { return std::exchange(fires_turn_, std::nullopt); }
    void show(SceneView& view, vec2f player, Params& params) const override;
    void act(Act what, Params& params) override;
    void perform(Params& params) override;
    void tell(lua::TableWriter& w) const override;

  private:
    /// Nobody plays: a new island comes out of the sea, and later the old one is back.
    void stepPerformance(f32 dt);
    void stepSounds(f32 dt, f32 hour, vec2f player);

  private:
    Land land_;
    Woods woods_;
    Brush brush_;
    Sky sky_;
    Houses houses_;
    Villagers villagers_;
    Boats boats_;
    Gulls gulls_;
    Lighthouse lighthouse_;
    vec2f church_{};
    Hand hand_;
    f64 seconds_ = 0.0;
    std::optional<f32> performs_;  // Seconds since it has begun
    std::optional<bool> fires_;    // Of the place. They burn in the evening.
    std::optional<bool> fires_turn_;
    f32 hour_ = -1.0F;  // Of the last step
    f32 evening_ = 0.0F;
    VoiceHnd waves_;
    VoiceHnd crickets_;
};
}  // namespace showcase
