#pragma once

#include <span>
#include <string_view>

#include "Scene.h"
#include "View.h"
#include "mle/core/Result.h"

namespace mle::light {
/// Names of the scenes that are always the same.
[[nodiscard]] std::span<const std::string_view> sceneNames();

/// One of sceneNames(), or "seed7" for a random mix of everything. Glows of enemies move with the time, in seconds.
[[nodiscard]] Expected<Scene> makeScene(std::string_view name, f32 time = 0.0F);
}  // namespace mle::light
