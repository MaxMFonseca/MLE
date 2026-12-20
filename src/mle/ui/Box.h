#pragma once

#include "mle/math/Types.h"
#include "mle/utils/Types.h"

namespace mle::ui {
struct Look;
struct Node;
class Tree;

/// Where an element is on the screen, in units
struct Box {
    vec2f pos{0.0F};  ///< Its upper left corner
    vec2f size{0.0F};
    f32 scale = 1.0F;  ///< A unit of its layout is so large, because of the keys `scale` and `zoom` of everything around it and its own `scale`.

    [[nodiscard]] vec2f end() const { return pos + size; }
    [[nodiscard]] vec2f middle() const { return pos + size * 0.5F; }
    [[nodiscard]] bool isEmpty() const { return size.x <= 0.0F || size.y <= 0.0F; }
    [[nodiscard]] bool contains(vec2f point) const { return point.x >= pos.x && point.y >= pos.y && point.x < end().x && point.y < end().y; }
    /// The part of it that is in the other one too
    [[nodiscard]] Box cutTo(const Box& other) const {
        const vec2f begin = glm::max(pos, other.pos);
        return {.pos = begin, .size = glm::max(vec2f{0.0F}, glm::min(end(), other.end()) - begin), .scale = scale};
    }

    bool operator==(const Box&) const = default;
};

/// From the box of its parent. Everything that has its place somewhere else, at the cursor or in the world, begins at the corner of the screen.
/// pos: Node::pos, or where it is on its way there
[[nodiscard]] Box boxIn(const Node& parent, const Box& parent_box, f32 parent_border, const Node& node, vec2f pos, const Look& look, vec2f screen);
/// Moves it back onto the screen as far as possible.
[[nodiscard]] Box pushedOnto(vec2f screen, Box box);
/// When nothing moves, and nobody points at anything
[[nodiscard]] Box boxOf(const Tree& tree, u32 node, vec2f screen);
}  // namespace mle::ui
