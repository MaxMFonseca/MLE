#pragma once

#include "mle/scene/Scene.h"

namespace showcase {
using namespace mle;

struct LanternLight {
    f32 power = 3.0F;
    f32 reach = 14.0F;
    bool shadow = true;
};

/// The last one of view.models gets a lantern into the right hand, and its light. The light stays beside his hip and does not sway like his hand, or
/// all the shadows around him would.
void holdLantern(SceneView& view, const ModelHnd& lantern, const LanternLight& light);
}  // namespace showcase
