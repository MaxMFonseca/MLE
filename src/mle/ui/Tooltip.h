#pragma once

#include "Pointing.h"
#include "Tree.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class LuaCore;

/// Shows the tooltip of what the player points at, after a moment. As long as one is there, the next one comes at once.
class Tooltip final {
  public:
    MLE_NO_COPY_MOVE(Tooltip)

    Tooltip(const Tree& tree, LuaCore& core) :
        tree_(&tree),
        core_(&core) {}

    /// runs: another number whenever something in Lua has run, because then the tooltip can say something else
    void update(const Pointing::TooltipOwner& owner, u32 runs, f32 dt);

    /// After something in Lua has run: it can have another element now.
    void findElement();

    [[nodiscard]] Id element() const { return element_; }  ///< Nothing when there is none.
    [[nodiscard]] Id owner() const { return owner_.id; }

  private:
    const Tree* tree_;
    LuaCore* core_;
    Pointing::TooltipOwner owner_{};
    Id element_{};
    f32 waited_ = 0.0F;        // Seconds that the player has pointed at the owner
    f32 since_closed_ = 1.0F;  // And since the last one was there
    u32 runs_ = 0;
};
}  // namespace mle::ui
