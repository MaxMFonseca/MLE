#include "Tree.h"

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
    return node;
}

bool Tree::apply(u32 node, Spec spec) {
    Spec& old = nodes_[node].spec;
    if (old == spec) {
        return false;
    }
    const bool other_text = old.letters != spec.letters || old.is_field != spec.is_field;
    const bool other_content =
        old.image != spec.image || old.crop != spec.crop || old.slice != spec.slice || old.line != spec.line || old.line_points != spec.line_points;
    const bool other_place = old.place != spec.place;
    const bool is_linked = nodes_[node].prev != NONE || nodes_[nodes_[node].parent].first == node;  // Otherwise order() comes for it soon.
    if (other_place && is_linked) {
        touchPlace(node);  // Its siblings fill the gap.
    }
    const bool other_scroll_reset = old.scroll_reset != spec.scroll_reset;
    old = std::move(spec);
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
}

void Tree::remove(u32 node) {
    const Node& gone = nodes_[node];
    Node& parent = nodes_[gone.parent];
    if (gone.isInFlow() || parent.spec.place.scroll != Scroll::NONE) {  // The content of a scroll area can be smaller now.
        touch(gone.parent);
    }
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
    destroy(node);
}

void Tree::destroy(u32 node) {
    for (u32 child = nodes_[node].first; child != NONE;) {
        const u32 next = nodes_[child].next;
        destroy(child);
        child = next;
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
}

void Tree::touchPlace(u32 node) {
    touch(nodes_[node].isInFlow() ? nodes_[node].parent : node);
}
}  // namespace mle::ui
