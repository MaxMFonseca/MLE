#pragma once

#include <memory>

#include "Front.h"
#include "mle/gpu/Image.h"

namespace mle::assets {
/// A cooked file with what is shown as long as the real thing is not there: a box of one meter that stands on the ground, a skeleton with one
/// joint, a clip of one second without a motion, a white material, and a picture, which has only facts here.
[[nodiscard]] FrontHnd makeStandIn();
/// The picture itself. Every other field is brighter.
[[nodiscard]] ImageHnd makeStandInPicture(const std::string& name, vec4u8 dark, vec4u8 bright);
}  // namespace mle::assets
