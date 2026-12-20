#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class Fonts;
class Images;

/// Gives every element its size and its place.
///
/// An element with `at` or `cell`, and a screen, stands alone: it changes nothing around it. So a layout goes from one of them to the next, from
/// the outside to the inside, and each one is done together with everything in it that is in the flow. That takes five steps:
///
///   1. from the outside in    the heights that do not depend on the content
///   2. from the inside out    the widths that the content would like to have, and the least that it can live with
///   3. from the outside in    the widths
///   4. from the inside out    texts break into lines, and with that the heights that the content would like to have
///   5. from the outside in    the heights and all places
class Layout final {
  public:
    MLE_NO_COPY_MOVE(Layout)

    /// All of them have to live longer.
    Layout(Tree& tree, Fonts& fonts, const Images& images) :
        tree_(&tree),
        fonts_(&fonts),
        images_(&images) {}

    /// Lays out what has changed. The result is the same as that of a layout of everything. screen: how many units it has
    void run(vec2f screen);
    /// The font of all texts that do not have another one
    void setFont(u16 font);

    /// What only the layout can see: something is wrong with the value of a key.
    struct Problem {
        u32 node = NONE;
        std::string_view key;
        std::string text;
    };
    /// Those since the last call
    [[nodiscard]] std::vector<Problem> takeProblems() { return std::exchange(problems_, {}); }

    /// All texts are measured again, because a font has other letters now.
    void forgetTexts();

    /// It lies somewhere on the screen, not on its parent.
    [[nodiscard]] static bool isOnScreen(const Node& node);

  private:
    struct Room {
        vec2f pos{0.0F};  // From the corner of the parent
        vec2f size{0.0F};
    };
    using Wish = Node::Wish;

    [[nodiscard]] bool isInDirty(u32 n) const;
    void layOutAlone(u32 n);
    [[nodiscard]] At atOf(const Node& node) const;
    [[nodiscard]] Room roomOf(const Node& node);
    void putInto(Node& node, const Room& room) const;

    // Step 1. outside: the inner height of the parent, or UNKNOWN
    void prepare(u32 n, f32 outside, bool is_first);
    void inherit(u32 n);
    void findProblems(u32 n);
    [[nodiscard]] bool hasFlow(const Node& node) const;
    [[nodiscard]] bool isImage(const Node& node) const;
    [[nodiscard]] vec2f imageSize(const Node& node) const;
    [[nodiscard]] f32 ratioOf(const Node& node) const;
    [[nodiscard]] f32 knownHeight(const Node& node, f32 outside) const;

    // Steps 2 and 4
    void findWish(u32 n, int axis);
    [[nodiscard]] Wish wishOfChildren(u32 n, int axis);
    [[nodiscard]] Wish wishOfLines(u32 n, int axis);
    [[nodiscard]] Wish wishOfContent(Node& node, int axis) const;

    // Steps 3 and 5
    void spread(u32 n, int axis);
    void breakRow(const Node& row, f32 room);
    /// Gives sizes to children that lie behind each other in this room.
    void share(const Node& parent, u32 first, u32 end, u32 line, int axis, f32 room);
    void giveWay(u32 first, u32 end, int axis, f64 missing);
    void shareRest(u32 first, u32 end, int axis, f64 left, bool scrolls);
    void placeAlong(const Node& parent, int axis, f32 room);
    void placeAcross(const Node& parent, int axis, f32 room);
    void placeInLines(const Node& parent, f32 room);
    [[nodiscard]] f32 sizeIn(const Node& node, int axis, f32 room) const;
    /// The same for a child of this parent
    [[nodiscard]] f32 sizeAcross(const Node& parent, const Node& child, int axis, f32 room) const;
    void useRatio(u32 n);

    /// Puts the heights of all lines of a grid or a wrapped row behind the others in line_heights_. Returns the height of all together.
    f32 pushLineHeights(const Node& parent);
    /// Finds out how large the content of a scroll area is, and moves it back when it went too far.
    void measureArea(Node& area) const;

    /// Calls fn(number, child) for each child in the flow.
    void forFlow(u32 first, u32 end, auto&& fn) const;

  private:
    Tree* tree_;
    Fonts* fonts_;
    const Images* images_;
    vec2f screen_{0.0F};
    u16 font_ = 0;
    std::vector<Problem> problems_;

    // Used as stacks, so that a layout needs no memory
    std::vector<u32> later_;         // Elements that stand alone in those that are laid out right now
    std::vector<f32> line_heights_;  // Of the grids and wrapped rows
    std::vector<u32> areas_;         // Scroll areas whose content may be another one
};
}  // namespace mle::ui
