#pragma once

#include "mle/assets/AssetHnd.h"
#include "mle/scene/Scene.h"

namespace showcase {
using namespace mle;

/// The sky over an open place, with sun or moon, stars and clouds. It always is around the camera, and nothing gets its light: that comes from the Daylight.
class Sky final {
  public:
    Sky();

    void show(SceneView& view) const;

  private:
    LiveMeshPtr dome_;
};
}  // namespace showcase
