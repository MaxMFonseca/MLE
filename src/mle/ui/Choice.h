#pragma once

#include <vector>

#include "Directions.h"
#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// Which control is chosen when a page opens, when another one closes above it, or when the chosen one is gone. While keys are used, something is
/// always chosen in what is modal.
class Choice final {
  public:
    MLE_NO_COPY_MOVE(Choice)

    Choice(const Tree& tree, const Directions& directions) :
        tree_(&tree),
        directions_(&directions) {}

    /// It is there, belongs to this modal and not to one in it, and takes input.
    [[nodiscard]] bool isPossible(Id id, u32 modal) const;
    /// The first of these: something new with `first`; what was chosen here before; and when that is gone, in what is left of everything around it
    /// what has `first`, or the nearest one. When the modal is new, what has `first`, or its first control. NONE when it has no control.
    [[nodiscard]] u32 best(u32 modal) const;

    /// This one is chosen in there now.
    void remember(u32 modal, Id chosen);
    /// Of everything modal that is gone
    void forgetGone();

  private:
    struct Memory {
        Id modal{};
        Id chosen{};
        vec2f middle{0.0F};
        std::vector<Id> around{};  // From its parent to the modal
        u32 newest = 0;            // What was born until then was there when it was chosen.
    };

  private:
    const Tree* tree_;
    const Directions* directions_;
    std::vector<Memory> memories_;
};
}  // namespace mle::ui
