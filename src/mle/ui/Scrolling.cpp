#include "Scrolling.h"

#include <algorithm>
#include <cmath>

#include "mle/math/Easing.h"

namespace mle::ui {
namespace {
constexpr f32 WHEEL_UNITS = 100.0F;
constexpr f32 WHEEL_ZOOM = 1.15F;
constexpr f32 GLIDE_SECONDS = 0.1F;
constexpr f32 STICK_SPEED = 1200.0F;  // Units in a second
constexpr f32 TOLERANCE = 0.01F;      // Units
constexpr f32 ROOM = 40.0F;           // Around what has to be seen

/// A wheel turns up and down, and an area that only moves sideways goes that way then.
vec2f wayIn(const Node& area, vec2f steps) {
    switch (area.spec.place.scroll) {
        case Scroll::X:
            return {steps.x != 0.0F ? steps.x : -steps.y, 0.0F};
        case Scroll::Y:
            return {0.0F, -steps.y};
        case Scroll::FREE:
            return {steps.x, -steps.y};
        case Scroll::NONE:
            break;
    }
    return vec2f{0.0F};
}
}  // namespace

bool Scrolling::wheel(u32 from, vec2f steps, vec2f point) {
    for (u32 n = from; n != NONE; n = (*tree_)[n].parent) {
        const Node& node = (*tree_)[n];
        if (node.spec.place.scroll == Scroll::FREE && node.spec.zoom.x != node.spec.zoom.y && steps.y != 0.0F) {
            const f32 before = node.zoom;
            zoom(n, std::pow(WHEEL_ZOOM, steps.y), point);
            if ((*tree_)[n].zoom != before) {
                return true;
            }
        } else if (node.spec.place.scroll != Scroll::NONE && move(n, wayIn(node, steps) * WHEEL_UNITS / node.zoom, true)) {
            return true;
        }
        if (node.spec.place.modal) {
            return false;
        }
    }
    return false;
}

u32 Scrolling::stick(u32 from, vec2f direction, f32 dt) {
    for (u32 n = from; n != NONE; n = (*tree_)[n].parent) {
        const Node& node = (*tree_)[n];
        const vec2f way = vec2f{direction.x, -direction.y} * STICK_SPEED * dt / node.zoom;
        if (node.spec.place.scroll != Scroll::NONE && move(n, way, false)) {
            return n;
        }
        if (node.spec.place.modal) {
            return NONE;
        }
    }
    return NONE;
}

bool Scrolling::move(u32 area, vec2f units, bool glides) {
    Node& node = (*tree_)[area];
    const vec2f before = goalOf(area);
    vec2f goal = glm::clamp(before + units, node.scrollBegin(), node.scrollEnd());
    for (const int axis : {0, 1}) {
        goal[axis] = node.scrolls(axis) ? goal[axis] : before[axis];
    }
    if (glm::distance(goal, before) < TOLERANCE) {
        return false;
    }
    const Id id = tree_->idOf(area);
    std::erase_if(glides_, [&](const Glide& glide) { return glide.area == id; });
    if (glides) {
        glides_.push_back({.area = id, .from = node.scrolled, .to = goal});
    } else {
        node.scrolled = goal;
    }
    tree_->repaint(area);
    return true;
}

void Scrolling::moveTo(u32 area, vec2f place) {
    std::erase_if(glides_, [&](const Glide& glide) { return glide.area == tree_->idOf(area); });
    move(area, place - (*tree_)[area].scrolled, false);
}

void Scrolling::forgetReset() {
    std::erase_if(glides_, [&](const Glide& glide) { return tree_->has(glide.area) && (*tree_)[glide.area.node].is_at_beginning; });
}

vec2f Scrolling::goalOf(u32 area) const {
    const auto it = std::ranges::find(glides_, tree_->idOf(area), &Glide::area);
    return it != glides_.end() ? it->to : (*tree_)[area].scrolled;
}

void Scrolling::zoom(u32 area, f32 factor, vec2f point) {
    Node& node = (*tree_)[area];
    std::erase_if(glides_, [&](const Glide& glide) { return glide.area == tree_->idOf(area); });
    const f32 zoom = std::clamp(node.zoom * factor, node.spec.zoom.x, node.spec.zoom.y);
    const vec2f place = (point - node.box.pos) / std::max(node.box.scale, TOLERANCE);
    node.scrolled += place / node.zoom - place / zoom;
    node.zoom = zoom;
    node.scrolled = glm::clamp(node.scrolled, node.scrollBegin(), node.scrollEnd());
    tree_->repaint(area);
}

void Scrolling::reveal(u32 node) {
    Box box = (*tree_)[node].box;
    bool is_outside = (*tree_)[node].spec.place.modal;  // Of everything that is in the same modal
    for (u32 n = (*tree_)[node].parent; n != NONE && !is_outside; n = (*tree_)[n].parent) {
        const Node& area = (*tree_)[n];
        is_outside = area.spec.place.modal;
        if (area.spec.place.scroll == Scroll::NONE) {
            continue;
        }
        const f32 scale = area.box.scale * area.zoom;  // Of its content
        const vec2f before = goalOf(n);
        box.pos -= (before - area.scrolled) * scale;
        vec2f way{0.0F};
        for (const int axis : {0, 1}) {
            const f32 room = std::min(ROOM * area.box.scale, area.box.size[axis] * 0.25F);
            const f32 too_early = box.pos[axis] - area.box.pos[axis] - room;
            const f32 too_late = box.end()[axis] - area.box.end()[axis] + room;
            way[axis] = too_early < 0.0F ? too_early : std::clamp(too_late, 0.0F, too_early);  // Its beginning is more important than its end.
        }
        move(n, way / std::max(scale, TOLERANCE), true);
        box.pos -= (goalOf(n) - before) * scale;
    }
}

bool Scrolling::canMove(u32 area, int axis) const {
    const Node& node = (*tree_)[area];
    return node.scrolls(axis) && node.scrollEnd()[axis] - node.scrollBegin()[axis] > TOLERANCE;
}

u32 Scrolling::areaAround(u32 node) const {
    for (; node != NONE; node = (*tree_)[node].parent) {
        if (canMove(node, 0) || canMove(node, 1)) {
            return node;
        }
        if ((*tree_)[node].spec.place.modal) {
            break;
        }
    }
    return NONE;
}

u32 Scrolling::firstIn(u32 node) const {
    if (canMove(node, 0) || canMove(node, 1)) {
        return node;
    }
    u32 found = NONE;
    for (u32 child = (*tree_)[node].first; child != NONE && found == NONE; child = (*tree_)[child].next) {
        found = (*tree_)[child].spec.place.modal ? NONE : firstIn(child);
    }
    return found;
}

void Scrolling::update(f32 dt) {
    std::erase_if(glides_, [&](Glide& glide) {
        if (!tree_->has(glide.area)) {
            return true;
        }
        Node& area = (*tree_)[glide.area.node];
        if (area.spec.place.scroll == Scroll::NONE) {
            return true;
        }
        glide.seconds += dt;
        glide.to = glm::clamp(glide.to, area.scrollBegin(), area.scrollEnd());
        const vec2f scrolled = glm::mix(glide.from, glide.to, ease::outQuad(glide.seconds / GLIDE_SECONDS));
        area.scrolled = glm::clamp(scrolled, area.scrollBegin(), area.scrollEnd());  // It may have less in it than when the glide began.
        tree_->repaint(glide.area.node);
        return glide.seconds >= GLIDE_SECONDS;
    });
}
}  // namespace mle::ui
