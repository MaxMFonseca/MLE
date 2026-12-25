#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"

namespace mle::ui {
/// What looks wrong on the screen: nothing of it is seen, it does not fit, or it is cut. Each line begins with the way to its element.
[[nodiscard]] std::vector<std::string> misfits(const Tree& tree, vec2f screen, const std::function<std::string(u32 node)>& path);
}  // namespace mle::ui
