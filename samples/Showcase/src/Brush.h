#pragma once

#include <vector>

#include "Land.h"
#include "Params.h"
#include "Stage.h"
#include "mle/assets/AssetHnd.h"
#include "mle/audio/VoiceHnd.h"
#include "mle/scene/LiveMesh.h"

namespace showcase {
/// The mouse of the player on the land: a ring that lies on it and shows what will change, and the change itself.
class Brush final {
  public:
    Brush();

    void touch(const Hand& hand) { hand_ = hand; }
    void step(f32 dt, Land& land, Params::Land& params);
    void show(SceneView& view) const;

  private:
    /// Lies on the land and on the sea, also when both have just changed
    void makeRing(const Land& land, vec2f at, f32 radius);

  private:
    MaterialHnd material_;
    Hand hand_;
    std::optional<vec2f> at_;
    f32 height_ = 0.0F;  // That flattening goes to: the one where it has begun
    bool flattens_ = false;
    f32 since_splash_ = 10.0F;  // Seconds
    f32 works_ = 0.0F;          // 0 to 1: how loud the earth is
    f32 turn_ = 0.0F;           // Of the ring, in radians
    LiveMeshPtr ring_;
    VoiceHnd earth_;
};
}  // namespace showcase
