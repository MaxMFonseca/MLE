#include "Tree.h"

#include <algorithm>
#include <utility>

namespace mle::ui {
namespace {
/// Nothing around it changes because of what is in it.
bool isClosed(const Node& node) {
    using Kind = Size::Kind;
    return !node.isInFlow() || (node.spec.place.size[0].kind == Kind::UNITS && node.spec.place.size[1].kind == Kind::UNITS);
}
}  // namespace

Tree::Tree() :
    nodes_(1) {
    nodes_[ROOT].spec.place.at = At::FILL;
    nodes_[ROOT].birth = 1;
}

u32 Tree::create(u32 parent, u32 birth) {
    u32 node = as<u32>(nodes_.size());
    if (free_.empty()) {
        nodes_.emplace_back();
    } else {
        node = free_.back();
        free_.pop_back();
    }
    nodes_[node].parent = parent;
    nodes_[node].birth = birth;
    newest_birth_ = birth;
    return node;
}

bool Tree::apply(u32 node, Spec spec) {
    Spec& old = nodes_[node].spec;
    if (old == spec) {
        return false;
    }
    const bool other_text = old.letters != spec.letters || old.is_field != spec.is_field;
    const bool other_content = old.image != spec.image || old.crop != spec.crop || old.slice != spec.slice || old.line != spec.line ||
                               old.line_points != spec.line_points || old.zoom != spec.zoom;
    const bool other_place = old.place != spec.place;
    const bool is_linked = nodes_[node].prev != NONE || nodes_[nodes_[node].parent].first == node;  // Otherwise order() comes for it soon.
    if (other_place && is_linked) {
        touchPlace(node);  // Its siblings fill the gap.
    }
    const bool other_scroll_reset = old.scroll_reset != spec.scroll_reset;
    const bool types_again = old.text != spec.text || old.typed <= 0.0F;
    if (spec.place.modal && !old.place.modal) {
        nodes_[node].opened = ++last_opened_;
    }
    old = std::move(spec);
    if (types_again && nodes_[node].motion) {
        nodes_[node].motion->typeAgain();
    }
    repaint(node);
    if (other_place && (is_linked || !nodes_[node].isInFlow())) {
        touchPlace(node);
    }
    if (other_text || other_content || other_scroll_reset) {
        nodes_[node].is_new_text = nodes_[node].is_new_text || other_text;
        nodes_[node].is_at_beginning = nodes_[node].is_at_beginning || other_scroll_reset;
        touch(node);
    }
    return true;
}

void Tree::order(u32 parent, std::span<const u32> children) {
    u32 there = nodes_[parent].first;
    const auto is_there = [&](u32 child) { return child == std::exchange(there, there == NONE ? NONE : nodes_[there].next); };
    if (std::ranges::all_of(children, is_there) && there == NONE) {
        return;
    }
    const auto skip = [&](u32 node) {
        while (node != NONE && !nodes_[node].isInFlow()) {
            node = nodes_[node].next;
        }
        return node;
    };
    bool is_other_flow = false;
    u32 before = skip(nodes_[parent].first);
    for (const u32 child : children) {
        if (nodes_[child].isInFlow()) {
            is_other_flow = is_other_flow || child != before;
            before = is_other_flow ? NONE : skip(nodes_[child].next);
        }
    }
    is_other_flow = is_other_flow || before != NONE;

    u32 last = NONE;
    for (const u32 child : children) {
        (last == NONE ? nodes_[parent].first : nodes_[last].next) = child;
        nodes_[child].prev = last;
        last = child;
    }
    (last == NONE ? nodes_[parent].first : nodes_[last].next) = NONE;
    nodes_[parent].last = last;
    if (is_other_flow) {
        touch(parent);
    }
    repaint(parent);
}

void Tree::remove(u32 node) {
    const u32 parent = nodes_[node].parent;
    if (nodes_[node].isInFlow() || nodes_[parent].spec.place.scroll != Scroll::NONE) {  // The content of a scroll area can be smaller now.
        touch(parent);
    }
    repaint(node);
    unlink(node);
    const auto& changes = nodes_[node].spec.changes;
    if (nodes_[node].was_painted && std::ranges::contains(changes, Change::When::EXIT, &Change::when)) {
        markAsLeaving(node);
        nodes_[node].next = std::exchange(nodes_[parent].leaving, node);
    } else {
        destroy(node);
    }
}

void Tree::finish(u32 node) {
    repaint(node);
    u32* place = &nodes_[nodes_[node].parent].leaving;
    while (*place != node) {
        place = &nodes_[*place].next;
    }
    *place = nodes_[node].next;
    destroy(node);
}

void Tree::raise(u32 node) {
    std::vector<u32> modals;
    for (u32 n = 1; n < nodes_.size(); ++n) {
        if (nodes_[n].birth != 0 && nodes_[n].spec.place.modal && isInside(n, node)) {
            modals.push_back(n);
        }
    }
    std::ranges::sort(modals, {}, [&](u32 n) { return nodes_[n].opened; });
    for (const u32 n : modals) {
        nodes_[n].opened = ++last_opened_;
    }
    repaint(node);
}

u32 Tree::nearestWith(Id id, HandlerFlags handlers, bool or_field) const {
    u32 node = has(id) ? id.node : NONE;
    while (node != NONE && !nodes_[node].spec.handlers.any(handlers) && !(or_field && nodes_[node].spec.is_field)) {
        node = around(node);
    }
    return node;
}

bool Tree::isDisabled(u32 node) const {
    while (node != NONE && !nodes_[node].spec.disabled) {
        node = nodes_[node].parent;
    }
    return node != NONE;
}

bool Tree::isInside(u32 node, u32 area) const {
    while (node != area && node != NONE) {
        node = nodes_[node].parent;
    }
    return node != NONE;
}

void Tree::unlink(u32 node) {
    const Node& gone = nodes_[node];
    Node& parent = nodes_[gone.parent];
    if (gone.prev != NONE) {
        nodes_[gone.prev].next = gone.next;
    } else if (parent.first == node) {
        parent.first = gone.next;
    }
    if (gone.next != NONE) {
        nodes_[gone.next].prev = gone.prev;
    } else if (parent.last == node) {
        parent.last = gone.prev;
    }
}

void Tree::markAsLeaving(u32 node) {
    nodes_[node].birth = 0;
    nodes_[node].is_dirty = false;
    for (u32 child = nodes_[node].first; child != NONE; child = nodes_[child].next) {
        markAsLeaving(child);
    }
}

void Tree::destroy(u32 node) {
    for (const u32 first : {nodes_[node].first, nodes_[node].leaving}) {
        for (u32 child = first; child != NONE;) {
            const u32 next = nodes_[child].next;
            destroy(child);
            child = next;
        }
    }
    nodes_[node] = {};
    free_.push_back(node);
}

void Tree::touch(u32 node) {
    while (!isClosed(nodes_[node])) {
        node = nodes_[node].parent;
    }
    if (!nodes_[node].is_dirty) {
        nodes_[node].is_dirty = true;
        dirty_.push_back(node);
    }
    repaint(node);
}

void Tree::repaint(u32 node) {
    needs_painting_ = true;
    while (node != ROOT && nodes_[node].parent != ROOT) {
        node = nodes_[node].parent;
    }
    nodes_[node].needs_painting = true;
}

void Tree::touchPlace(u32 node) {
    touch(nodes_[node].isInFlow() ? nodes_[node].parent : node);
}
}  // namespace mle::ui
