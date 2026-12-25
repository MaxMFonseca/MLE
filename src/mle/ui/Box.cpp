#include "Box.h"

#include <algorithm>

#include "Layout.h"

namespace mle::ui {
Box boxIn(const Node& parent, const Box& parent_box, const Node& node, vec2f screen) {
    const Place& place = node.spec.place;
    const Look& look = node.spec.look;
    const bool is_on_screen = Layout::isOnScreen(node);
    const Box around = is_on_screen ? Box{.size = screen} : parent_box;
    Box box{
        .pos = around.pos + (node.pos + look.shift - (is_on_screen ? vec2f{0.0F} : parent.scrolled)) * around.scale,
        .size = node.size * around.scale,
        .scale = around.scale * look.scale,
    };
    if (place.modal) {  // It stays on the screen, on the other side of its parent when it has to.
        if (place.at == At::RIGHT_OF && box.end().x > screen.x) {
            box.pos.x = around.pos.x - box.size.x;
        }
        if (place.at == At::BELOW && box.end().y > screen.y) {
            box.pos.y = around.pos.y - box.size.y;
        }
        box.pos = glm::max(vec2f{0.0F}, glm::min(box.pos, screen - box.size));
    }
    box.pos += box.size * (1.0F - look.scale) * 0.5F;  // It gets smaller around its middle.
    box.size *= look.scale;
    if (place.at == At::FILL && !is_on_screen) {
        const vec2f border{std::min(parent.spec.look.border * parent_box.scale, std::min(box.size.x, box.size.y) * 0.5F)};
        box.pos += border;
        box.size -= border * 2.0F;
    }
    return box;
}

Box boxOf(const Tree& tree, u32 node, vec2f screen) {
    if (node == Tree::ROOT) {
        return {.size = screen};
    }
    const u32 parent = tree[node].parent;
    return boxIn(tree[parent], boxOf(tree, parent, screen), tree[node], screen);
}
}  // namespace mle::ui
