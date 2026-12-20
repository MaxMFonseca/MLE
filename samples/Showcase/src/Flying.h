#pragma once

#include <vector>

#include "Params.h"
#include "mle/audio/VoiceHnd.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// What flies around in every scene when the panel says so: small lamps without shadows, and something that hums, so somebody can hear where it is.
class Flying final {
  public:
    Flying();

    [[nodiscard]] std::vector<std::string> assets() const { return {ball_.name()}; }
    /// The lamps stay around `middle`, at most so far away. The humming goes around the player.
    void step(f32 dt, f64 seconds, vec2f middle, vec2f reach, vec2f player, Params& params);
    void show(SceneView& view, Params& params) const;

  private:
    void stepHum(f32 dt, vec2f player, Params::Sound& params);

  private:
    ModelHnd ball_;
    std::vector<Moving<vec3f>> lamps_;
    VoiceHnd hum_;
    f32 hum_angle_ = 0.0F;
    Moving<vec3f> hum_pos_{};
};
}  // namespace showcase
