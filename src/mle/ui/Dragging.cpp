#include "Dragging.h"

#include <tuple>
#include <utility>

#include "LuaCore.h"

namespace mle::ui {
void Dragging::begin(u32 element) {
    const Node& node = (*tree_)[element];
    element_ = tree_->idOf(element);
    scale_ = node.box.scale;
    grab_ = node.spec.grab.value_or(node.size * 0.5F) * scale_;
    place_ = node.box.middle();
}

void Dragging::moveOver(Id place) {
    const Id over = isPlace(place) ? place : Id{};
    const bool is_accepted = over.birth != 0 && isAccepted(over);
    if (tree_->has(over)) {
        place_ = (*tree_)[over.node].box.middle();
    }
    std::ignore = core_->call("drag", element_.node, element_.birth, over.node, over.birth, is_accepted);
}

bool Dragging::isPlace(Id id) const {
    return tree_->has(id) && (*tree_)[id.node].spec.handlers.have(HandlerFlagBits::DROP) && !tree_->isDisabled(id.node);
}

bool Dragging::isAccepted(Id place) const {
    const Id holder = tree_->idOf(tree_->nearestWith(place, HandlerFlagBits::ACCEPTS));
    return holder.birth == 0 || core_->call<bool>("accepts", element_.node, element_.birth, place.node, place.birth, holder.node, holder.birth).value_or(false);
}

bool Dragging::dropOn(Id place) {
    const Id holder = tree_->idOf(tree_->nearestWith(place, HandlerFlagBits::ON_DROP));
    if (!isActive() || !isPlace(place) || holder.birth == 0 || !isAccepted(place)) {
        return false;
    }
    std::ignore = core_->call("drop", element_.node, element_.birth, place.node, place.birth, holder.node, holder.birth);
    return true;
}

void Dragging::end() {
    if (std::exchange(element_, {}).birth != 0) {
        std::ignore = core_->call("drag");
    }
}
}  // namespace mle::ui
