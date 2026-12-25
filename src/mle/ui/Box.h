#pragma once

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"

namespace mle::ui {
/// Where an element is on the screen, in units
struct Box {
    vec2f pos{0.0F};  ///< Its upper left corner
    vec2f size{0.0F};
    f32 scale = 1.0F;  ///< A unit of its layout is so large, because of the key `scale` of everything around it and of itself.

    [[nodiscard]] vec2f end() const { return pos + size; }
};

/// From the box of its parent. Everything that has its place somewhere else, at the cursor or in the world, begins at the corner of the screen.
[[nodiscard]] Box boxIn(const Node& parent, const Box& parent_box, const Node& node, vec2f screen);
/// The same with every element around it
[[nodiscard]] Box boxOf(const Tree& tree, u32 node, vec2f screen);
}  // namespace mle::ui
