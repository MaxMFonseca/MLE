#pragma once

#include <expected>
#include <optional>
#include <string>
#include <utility>

#include "Skeleton.h"

namespace mle::cook {
/// What an animation does with a skeleton, or nothing when it leaves it alone. The skeleton gets the poses. A clip that needs more than
/// `max_frames` is an error.
std::expected<std::optional<std::pair<ClipInfo, Bytes>>, std::string> cookClip(const cgltf_animation& animation, Skeleton& skeleton, usize max_frames);
}  // namespace mle::cook
