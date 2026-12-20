#include "Directions.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mle::ui {
namespace {
constexpr f32 FAR = std::numeric_limits<f32>::infinity();

/// Its children have no order that a direction could follow.
bool isFree(const Place& place) {
    return place.columns > 0 || place.wrap || place.scroll == Scroll::FREE;
}

f32 middleOf(const Box& box, int axis) {
    return box.pos[axis] + box.size[axis] * 0.5F;
}

/// From one edge to the next one that comes in this direction. Below 0 when they lie over each other.
f32 gapBetween(const Box& a, const Box& b, int axis, bool is_forward) {
    return is_forward ? b.pos[axis] - a.end()[axis] : a.pos[axis] - b.end()[axis];
}
}  // namespace

bool Directions::isControl(u32 node) const {
    const Node& each = (*tree_)[node];
    const bool is_one = dragged_.birth != 0 ? each.spec.handlers.have(HandlerFlagBits::DROP) && !tree_->isDisabled(node) : each.spec.isControl();
    return is_one && each.birth != 0 && !each.box.isEmpty();
}

void Directions::forChildren(u32 node, auto&& fn) const {
    for (u32 child = (*tree_)[node].first; child != NONE; child = (*tree_)[child].next) {
        const Place& place = (*tree_)[child].spec.place;
        if (!place.modal && place.at != At::WORLD && tree_->idOf(child) != dragged_) {
            fn(child);
        }
    }
}

void Directions::forControls(u32 area, auto&& fn) const {
    forChildren(area, [&](u32 child) {
        if (isControl(child)) {
            fn(child);
        }
        forControls(child, fn);
    });
}

bool Directions::hasControl(u32 node) const {
    bool has = isControl(node);
    forChildren(node, [&](u32 child) { has = has || hasControl(child); });
    return has;
}

u32 Directions::outermostFirst(u32 area, u32 born_after) const {
    std::vector<u32> all;  // One level after the other
    forChildren(area, [&](u32 child) { all.push_back(child); });
    for (usize i = 0; i < all.size(); ++i) {
        const Node& node = (*tree_)[all[i]];
        if (node.spec.first && node.birth > born_after && hasControl(all[i])) {
            return all[i];
        }
        forChildren(all[i], [&](u32 child) { all.push_back(child); });
    }
    return NONE;
}

u32 Directions::firstIn(u32 area) const {
    for (u32 first = outermostFirst(area, 0); first != NONE; first = outermostFirst(area, 0)) {
        if (isControl(first)) {
            return first;
        }
        area = first;
    }
    u32 found = NONE;
    forControls(area, [&](u32 control) { found = found == NONE ? control : found; });
    return found == NONE && isControl(area) ? area : found;
}

u32 Directions::newFirstIn(u32 area, u32 birth) const {
    const u32 first = outermostFirst(area, birth);
    return first == NONE || isControl(first) ? first : firstIn(first);
}

u32 Directions::bestIn(u32 area, vec2f point) const {
    if (outermostFirst(area, 0) != NONE) {
        return firstIn(area);
    }
    u32 best = NONE;
    f32 least = FAR;
    forControls(area, [&](u32 control) {
        const f32 distance = glm::distance((*tree_)[control].box.middle(), point);
        if (distance < least) {
            least = distance;
            best = control;
        }
    });
    return best == NONE && isControl(area) ? area : best;
}

u32 Directions::nearestVisible(u32 area, vec2f point) const {
    u32 best = NONE;
    f32 least = FAR;
    forControls(area, [&](u32 control) {
        const vec2f middle = (*tree_)[control].box.middle();
        const f32 distance = glm::distance(middle, point);
        if (distance < least && (*tree_)[area].box.contains(middle)) {
            least = distance;
            best = control;
        }
    });
    return best;
}

u32 Directions::onlyIn(u32 area) const {
    u32 found = isControl(area) ? area : NONE;
    usize count = found != NONE ? 1 : 0;
    forControls(area, [&](u32 control) {
        found = control;
        ++count;
    });
    return count == 1 ? found : NONE;
}

std::vector<u32> Directions::sorted(u32 area, vec2f point) const {
    std::vector<u32> all;
    forControls(area, [&](u32 control) { all.push_back(control); });
    std::ranges::stable_sort(all, {}, [&](u32 control) { return glm::distance((*tree_)[control].box.middle(), point); });
    return all;
}

u32 Directions::beside(u32 child, u32 parent, u32 from, Direction direction) const {
    const Step step{from, direction};
    const Place& place = (*tree_)[parent].spec.place;
    if (isFree(place) || !(*tree_)[child].isInFlow()) {
        return nearest(step, parent, child, false);
    }
    if ((place.dir == Dir::ROW) == (step.axis() == 0)) {
        u32 found = NONE;
        const auto look_at = [&](u32 next) {
            if (found == NONE && (*tree_)[next].isInFlow() && !(*tree_)[next].spec.place.modal && tree_->idOf(next) != dragged_) {
                found = enter(next, step);
            }
        };
        for (u32 next = (*tree_)[child].next; step.isForward() && next != NONE; next = (*tree_)[next].next) {
            look_at(next);
        }
        for (u32 next = (*tree_)[child].prev; !step.isForward() && next != NONE; next = (*tree_)[next].prev) {
            look_at(next);
        }
        if (found != NONE) {
            return found;
        }
    }
    return nearest(step, parent, child, true);
}

u32 Directions::enter(u32 node, const Step& step) const {
    if (isControl(node)) {
        return node;
    }
    if (const u32 first = outermostFirst(node, 0); first != NONE) {
        return enter(first, step);
    }
    const Box& from = (*tree_)[step.from].box;
    const Place& place = (*tree_)[node].spec.place;
    const int axis = step.axis();
    const bool goes_along = (place.dir == Dir::ROW) == (axis == 0);
    u32 best = NONE;
    f32 least = FAR;
    forChildren(node, [&](u32 child) {
        const u32 inside = enter(child, step);
        if (inside == NONE) {
            return;
        }
        const Box& to = (*tree_)[inside].box;
        const f32 along = step.isForward() ? to.pos[axis] - from.pos[axis] : from.end()[axis] - to.end()[axis];
        const f32 across = std::abs(middleOf(to, 1 - axis) - middleOf(from, 1 - axis));
        const f32 distance = isFree(place) ? along + across : goes_along ? along : across;
        if (distance < least) {
            least = distance;
            best = inside;
        }
    });
    return best;
}

u32 Directions::nearest(const Step& step, u32 area, u32 except, bool only_at) const {
    const Box& from = (*tree_)[step.from].box;
    const int axis = step.axis();
    u32 best = NONE;
    f32 least = FAR;
    const auto look_at = [&](u32 control) {
        const Box& to = (*tree_)[control].box;
        const f32 begin = step.isForward() ? to.pos[axis] - middleOf(from, axis) : middleOf(from, axis) - to.end()[axis];
        if (control == step.from || begin < 0.0F) {
            return;
        }
        const f32 along = std::max(0.0F, gapBetween(from, to, axis, step.isForward()));
        const f32 across = std::max({0.0F, gapBetween(from, to, 1 - axis, true), gapBetween(from, to, 1 - axis, false)});
        const f32 middles = std::abs(middleOf(to, 1 - axis) - middleOf(from, 1 - axis));
        const f32 distance = along + 3.0F * across + 0.2F * middles;
        if (distance < least) {
            least = distance;
            best = control;
        }
    };
    forChildren(area, [&](u32 child) {
        if (child == except || (only_at && (*tree_)[child].isInFlow())) {
            return;
        }
        if (isControl(child)) {
            look_at(child);
        }
        forControls(child, look_at);
    });
    return best;
}

u32 Directions::page(u32 from, bool up) const {
    u32 area = from;
    while (area != NONE && !((*tree_)[area].scrolls(1) && (*tree_)[area].scrollEnd().y > (*tree_)[area].scrollBegin().y)) {
        area = (*tree_)[area].spec.place.modal ? NONE : (*tree_)[area].parent;
    }
    if (area == NONE) {
        return NONE;
    }
    const vec2f begin = (*tree_)[from].box.middle();
    const f32 way = up ? -1.0F : 1.0F;
    const vec2f goal = begin + vec2f{0.0F, way * (*tree_)[area].box.size.y};
    u32 best = NONE;
    f32 least = FAR;
    forControls(area, [&](u32 control) {
        constexpr f32 HEIGHT_COUNTS_MORE = 100.0F;
        const vec2f middle = (*tree_)[control].box.middle();
        const f32 distance = std::abs(middle.y - goal.y) * HEIGHT_COUNTS_MORE + std::abs(middle.x - goal.x);
        if ((middle.y - begin.y) * way > 0.0F && distance < least) {
            least = distance;
            best = control;
        }
    });
    return best;
}
}  // namespace mle::ui
