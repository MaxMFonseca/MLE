#pragma once

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class LuaCore;

/// What the player carries from one place to another. Scripts read it as live.drag, which is false again whatever happens.
class Dragging final {
  public:
    MLE_NO_COPY_MOVE(Dragging)

    Dragging(const Tree& tree, LuaCore& core) :
        tree_(&tree),
        core_(&core) {}

    [[nodiscard]] bool isActive() const { return element_.birth != 0; }
    [[nodiscard]] Id element() const { return element_; }
    [[nodiscard]] vec2f grab() const { return grab_; }  ///< This point of it hangs at the cursor, in units of the screen.
    [[nodiscard]] f32 scale() const { return scale_; }
    [[nodiscard]] vec2f place() const { return place_; }  ///< Where it hangs without a mouse

    void begin(u32 element);
    /// It hangs over this element now. Only one with `drop` counts. Asks every time whether it can lie there, because that can change.
    void moveOver(Id place);
    /// Asks `accepts` of the place, or of the nearest element around it that has one. Without one everything fits.
    [[nodiscard]] bool isAccepted(Id place) const;
    /// Calls `on_drop`, if it can lie there. Returns whether it does.
    bool dropOn(Id place);
    /// Without one it goes back.
    void end();

  private:
    [[nodiscard]] bool isPlace(Id id) const;

  private:
    const Tree* tree_;
    LuaCore* core_;
    Id element_{};
    vec2f grab_{0.0F};
    f32 scale_ = 1.0F;
    vec2f place_{0.0F};
};
}  // namespace mle::ui
