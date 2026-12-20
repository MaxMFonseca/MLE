#pragma once

#include <string>
#include <vector>

#include "Crows.h"
#include "Dead.h"
#include "Stage.h"
#include "Wisps.h"
#include "mle/audio/VoiceHnd.h"

namespace showcase {
/// A night between graves. Whoever rings the bell wakes the dead, and they dance to a music of their own.
class Graveyard final : public Stage {
  public:
    Graveyard(const Place& place, Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const override;
    void step(f32 dt, vec2f player, f32 radius, Params& params) override;
    void show(SceneView& view, vec2f player, Params& params) const override;
    void act(Act what, Params& params) override;
    void perform(Params& params) override;
    void tell(lua::TableWriter& w) const override;

  private:
    void ring();
    /// How bright the lightning is now, from 0 to 1
    [[nodiscard]] f32 flash() const;
    /// The drums of the music come and go with the dance.
    void stepMusic(f32 dt, Params::Sound& params);

  private:
    Dead dead_;
    Wisps wisps_;
    Crows crows_;
    ModelHnd bell_;
    cook::Transform bell_place_{};
    bool has_bell_ = false;
    f32 since_ring_ = 100.0F;  // Seconds
    Moving<f32> swing_{};      // Radians
    f32 since_flash_ = 100.0F;
    bool has_danced_ = false;
    bool turns_music_ = false;  // Until it is as loud as it should be. After that, the slider of the panel can change it.
    VoiceHnd wind_;
};
}  // namespace showcase
