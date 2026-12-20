#pragma once

#include <vector>

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// Moves what is in scroll areas.
class Scrolling final {
  public:
    MLE_NO_COPY_MOVE(Scrolling)

    explicit Scrolling(Tree& tree) :
        tree_(&tree) {}

    /// The nearest area around an element, or itself, that can still move this way: a step of the wheel, up and right are positive. The area
    /// glides there. An area in all directions with `zoom` gets larger around this point instead. Returns false when there is none.
    bool wheel(u32 from, vec2f steps, vec2f point);
    /// The same for a stick, dt seconds long: the area moves at once. Returns the one that has moved, or NONE.
    u32 stick(u32 from, vec2f direction, f32 dt);
    /// Moves it by so many units of its content. glides: not at once
    bool move(u32 area, vec2f units, bool glides);
    /// The place at its upper left corner is this one now.
    void moveTo(u32 area, vec2f place);
    /// Before the layout: an area that goes back to its beginning does not glide on from there.
    void forgetReset();
    /// Something in the area that is at this point of the screen stays there.
    void zoom(u32 area, f32 factor, vec2f point);
    /// Moves everything around an element until it can be seen, with some room around it.
    void reveal(u32 node);

    /// Whether it is larger than what can be seen of it.
    [[nodiscard]] bool canMove(u32 area, int axis) const;
    /// The nearest one around an element, or itself, that can move at all, or NONE
    [[nodiscard]] u32 areaAround(u32 node) const;
    /// The first one in an element, or itself. What is modal in there does not belong to it.
    [[nodiscard]] u32 firstIn(u32 node) const;

    void update(f32 dt);
    [[nodiscard]] bool isMoving() const { return !glides_.empty(); }

  private:
    struct Glide {
        Id area;
        vec2f from{0.0F};
        vec2f to{0.0F};
        f32 seconds = 0.0F;
    };

    /// Where it is when it does not glide any more
    [[nodiscard]] vec2f goalOf(u32 area) const;

  private:
    Tree* tree_;
    std::vector<Glide> glides_;
};
}  // namespace mle::ui
