#pragma once

#include <string_view>

#include "Scene.h"
#include "mle/core/Result.h"

namespace mle::light {
/// "yard", "room" and others, see Scenes.cpp, or "seed7" for a random mix of everything. Always the same for the same name.
[[nodiscard]] Expected<Scene> makeScene(std::string_view name);
}  // namespace mle::light
