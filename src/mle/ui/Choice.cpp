#include "Choice.h"

#include <algorithm>

namespace mle::ui {
bool Choice::isPossible(Id id, u32 modal) const {
    if (!tree_->has(id) || !directions_->isControl(id.node)) {
        return false;
    }
    u32 n = id.node;
    while (n != NONE && n != modal) {
        n = tree_->around(n);
    }
    return n == modal;
}

u32 Choice::best(u32 modal) const {
    const auto memory = std::ranges::find(memories_, tree_->idOf(modal), &Memory::modal);
    if (memory == memories_.end()) {
        return directions_->firstIn(modal);
    }
    if (const u32 first = directions_->newFirstIn(modal, memory->newest); first != NONE) {
        return first;
    }
    if (isPossible(memory->chosen, modal)) {
        return memory->chosen.node;
    }
    for (const Id id : memory->around) {
        const u32 found = tree_->has(id) && tree_->isInside(id.node, modal) ? directions_->bestIn(id.node, memory->middle) : NONE;
        if (found != NONE) {
            return found;
        }
    }
    return directions_->bestIn(modal, memory->middle);  // It was the modal itself.
}

void Choice::remember(u32 modal, Id chosen) {
    const Id id = tree_->idOf(modal);
    auto memory = std::ranges::find(memories_, id, &Memory::modal);
    if (memory == memories_.end()) {
        memory = memories_.insert(memories_.end(), {.modal = id});
    }
    memory->chosen = chosen;
    memory->middle = (*tree_)[chosen.node].box.middle();
    memory->newest = tree_->newestBirth();
    memory->around.clear();
    for (u32 n = tree_->around(chosen.node); n != NONE; n = tree_->around(n)) {
        memory->around.push_back(tree_->idOf(n));
    }
}

void Choice::forgetGone() {
    std::erase_if(memories_, [&](const Memory& memory) { return !tree_->has(memory.modal); });
}
}  // namespace mle::ui
