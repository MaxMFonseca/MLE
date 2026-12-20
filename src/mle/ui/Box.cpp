#include "Box.h"

#include <algorithm>

#include "Layout.h"
#include "Tree.h"

namespace mle::ui {
Box boxIn(const Node& parent, const Box& parent_box, f32 parent_border, const Node& node, vec2f pos, const Look& look, vec2f screen) {
    const Place& place = node.spec.place;
    const bool is_on_screen = Layout::isOnScreen(node);
    const Box around = is_on_screen ? Box{.size = screen} : Box{parent_box.pos, parent_box.size, parent_box.scale * parent.zoom};
    Box box{
        .pos = around.pos + (pos + look.shift - (is_on_screen ? vec2f{0.0F} : parent.scrolled)) * around.scale,
        .size = node.size * around.scale,
        .scale = around.scale * look.scale,
    };
    if (place.modal) {  // It stays on the screen, on the other side of its parent when it has to.
        const vec2f mirrored = around.pos - box.size - look.shift * around.scale;
        if (place.at == At::RIGHT_OF && box.end().x > screen.x) {
            box.pos.x = mirrored.x;
        }
        if (place.at == At::BELOW && box.end().y > screen.y) {
            box.pos.y = mirrored.y;
        }
        box = pushedOnto(screen, box);
    }
    box.pos += box.size * (1.0F - look.scale) * 0.5F;  // It gets smaller around its middle.
    box.size *= look.scale;
    if (place.at == At::FILL && !is_on_screen) {
        const vec2f border{std::min(parent_border * parent_box.scale, std::min(box.size.x, box.size.y) * 0.5F)};
        box.pos += border;
        box.size -= border * 2.0F;
    }
    return box;
}

Box pushedOnto(vec2f screen, Box box) {
    box.pos = glm::max(vec2f{0.0F}, glm::min(box.pos, screen - box.size));
    return box;
}

Box boxOf(const Tree& tree, u32 node, vec2f screen) {
    if (node == Tree::ROOT) {
        return {.size = screen};
    }
    const Node& parent = tree[tree[node].parent];
    return boxIn(parent, boxOf(tree, tree[node].parent, screen), parent.spec.look.border, tree[node], tree[node].pos, tree[node].spec.look, screen);
}
}  // namespace mle::ui
