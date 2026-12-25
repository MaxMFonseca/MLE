#include "Misfits.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <string_view>
#include <utility>

#include "Box.h"

namespace mle::ui {
namespace {
constexpr f32 TOLERANCE = 0.5F;  // Units

bool isLarger(vec2f a, vec2f b) {
    return a.x > b.x + TOLERANCE || a.y > b.y + TOLERANCE;
}

vec2f innerSize(const Node& node) {
    const Sides& padding = node.spec.place.padding;
    return node.size - padding.start - padding.end;
}

/// Goes through all elements in the order in which they are painted.
class Search final {
  public:
    MLE_NO_COPY_MOVE(Search)

    Search(const Tree& tree, vec2f screen, const std::function<std::string(u32 node)>& path) :
        tree_(tree),
        screen_(screen),
        path_(path) {}

    void visitChildren(u32 parent, const Box& box, bool in_scroll_area) {
        const Node& node = tree_[parent];
        in_scroll_area = in_scroll_area || node.spec.place.scroll != Scroll::NONE;
        for (u32 child = node.first; child != NONE; child = tree_[child].next) {
            const Node& each = tree_[child];
            const Box child_box = boxIn(node, box, node.spec.look.border, each, each.pos, each.spec.look, screen_);
            visit(child, child_box, in_scroll_area);
            visitChildren(child, child_box, in_scroll_area);
        }
    }

    std::vector<std::string> list;

  private:
    void visit(u32 n, const Box& box, bool in_scroll_area) {
        const Node& node = tree_[n];
        const Spec& spec = node.spec;
        const Place& place = spec.place;
        const bool has_text = !spec.letters.empty();
        const bool has_background = std::ranges::any_of(spec.look.background, [](u32 color) { return color >> 24U != 0; });
        const bool is_seen = has_text || spec.image != 0 || !spec.view.empty() || has_background;
        const bool is_meant = spec.look.filled <= 0.0F || place.size[0].kind == Size::Kind::SHARE;  // Like an empty bar
        if (is_seen && !is_meant && (node.size.x <= 0.0F || node.size.y <= 0.0F)) {
            add(n, "has the size 0, nothing of it is seen");
        }
        if (has_text && hasFlow(node)) {
            add(n, "has a text and children in the flow, they lie on each other. Put the text into a child of its own");
        }
        const Node& parent = tree_[node.parent];
        if (node.isInFlow() && parent.spec.place.scroll == Scroll::NONE && isLarger(node.size, innerSize(parent))) {
            add(n, "is larger than the room in its parent");
        }
        const bool has_to_be_seen = has_text || spec.isControl();
        if (has_to_be_seen && !in_scroll_area && place.at != At::WORLD && (isLarger(vec2f{0.0F}, box.pos) || isLarger(box.end(), screen_))) {
            add(n, "sticks out of the screen");
        }
        if (has_text && !spec.is_field && node.text.isCut()) {
            add(n, "is cut");
        }
        if (has_text && !spec.is_field && !in_scroll_area && node.text.height() * node.font_size > innerSize(node).y + TOLERANCE) {
            add(n, "is higher than its box");
        }
    }

    [[nodiscard]] bool hasFlow(const Node& node) const {
        for (u32 child = node.first; child != NONE; child = tree_[child].next) {
            if (tree_[child].isInFlow()) {
                return true;
            }
        }
        return false;
    }

    void add(u32 n, std::string_view problem) {
        const std::string& text = tree_[n].spec.text;
        list.push_back(fmt::format("{}{} {}", path_(n), text.empty() ? "" : fmt::format(" \"{}\"", text), problem));
    }

  private:
    const Tree& tree_;
    vec2f screen_;
    const std::function<std::string(u32 node)>& path_;
};
}  // namespace

std::vector<std::string> misfits(const Tree& tree, vec2f screen, const std::function<std::string(u32 node)>& path) {
    Search search{tree, screen, path};
    search.visitChildren(Tree::ROOT, {.size = screen}, false);
    return std::move(search.list);
}
}  // namespace mle::ui
