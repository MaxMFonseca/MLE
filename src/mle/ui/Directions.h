#pragma once

#include <vector>

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
enum class Direction : u8 { UP, DOWN, LEFT, RIGHT };
[[nodiscard]] constexpr Direction opposite(Direction direction) {
    return as<Direction>(as<u32>(direction) ^ 1U);
}

/// Where keys and pad go. The order of the tables decides that, not only the picture: in a row and a column it is the next child that has a
/// control in it, everywhere else the nearest control. The places are those that the player sees, see Node::box.
///
/// What is modal in an area does not belong to it.
class Directions final {
  public:
    MLE_NO_COPY_MOVE(Directions)

    explicit Directions(const Tree& tree) :
        tree_(&tree) {}

    /// As long as this one is dragged, places to put it are chosen instead of controls.
    void setDragged(Id dragged) { dragged_ = dragged; }
    /// Whether it can be chosen, and be under the mouse.
    [[nodiscard]] bool isControl(u32 node) const;

    /// The nearest control in the chosen element itself
    [[nodiscard]] u32 inside(u32 from, Direction direction) const { return nearest({from, direction}, from, NONE, false); }
    /// From a child of `parent`, which has the chosen element in it, to something else in the parent
    [[nodiscard]] u32 beside(u32 child, u32 parent, u32 from, Direction direction) const;
    /// One height of the scroll area around it further
    [[nodiscard]] u32 page(u32 from, bool up) const;

    /// What has `first` in this area, otherwise its first control, otherwise itself if it is one
    [[nodiscard]] u32 firstIn(u32 area) const;
    /// The same only among elements that were born later than that. NONE when none of them has `first`
    [[nodiscard]] u32 newFirstIn(u32 area, u32 birth) const;
    /// What has `first`, otherwise the control that is nearest to this point, otherwise the area itself
    [[nodiscard]] u32 bestIn(u32 area, vec2f point) const;
    /// The nearest one to this point whose middle can be seen
    [[nodiscard]] u32 nearestVisible(u32 area, vec2f point) const;
    /// The only control in an area, or NONE when there are none or several
    [[nodiscard]] u32 onlyIn(u32 area) const;
    /// All controls in an area, the nearest ones to this point first
    [[nodiscard]] std::vector<u32> sorted(u32 area, vec2f point) const;

  private:
    struct Step {
        u32 from = NONE;
        Direction direction = Direction::UP;

        [[nodiscard]] int axis() const { return direction == Direction::LEFT || direction == Direction::RIGHT ? 0 : 1; }
        [[nodiscard]] bool isForward() const { return direction == Direction::DOWN || direction == Direction::RIGHT; }
    };

    /// Calls fn(child) for every child that belongs to the same modal.
    void forChildren(u32 node, auto&& fn) const;
    /// Calls fn(control) for every control in it.
    void forControls(u32 area, auto&& fn) const;
    [[nodiscard]] bool hasControl(u32 node) const;
    /// The element with `first` that is in the fewest others and has a control in it
    [[nodiscard]] u32 outermostFirst(u32 area, u32 born_after) const;

    /// The nearest one that begins behind the middle of where the step comes from. only_at: only in children with `at`
    [[nodiscard]] u32 nearest(const Step& step, u32 area, u32 except, bool only_at) const;
    /// Where a step goes that leads into this element
    [[nodiscard]] u32 enter(u32 node, const Step& step) const;

  private:
    const Tree* tree_;
    Id dragged_{};
};
}  // namespace mle::ui
