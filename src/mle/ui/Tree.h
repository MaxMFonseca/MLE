#pragma once

#include <array>
#include <memory>
#include <span>
#include <vector>

#include "Box.h"
#include "Motion.h"
#include "Spec.h"
#include "Text.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
constexpr u32 NONE = max<u32>();

/// An element that may be gone by now. Its number is used again, its birth is not.
struct Id {
    u32 node = NONE;
    u32 birth = 0;

    bool operator==(const Id&) const = default;
};

/// An element on the screen. Lengths are units.
struct Node {
    Spec spec{};
    Text text{};  // The letters of the spec with their places

    // Its neighbours, by their numbers
    u32 parent = NONE;
    u32 first = NONE;  // Child
    u32 last = NONE;
    u32 next = NONE;
    u32 prev = NONE;
    u32 leaving = NONE;        ///< The first child that its table does not have any more. They follow each other like the others.
    u32 birth = 0;             ///< Every element has another one. 0: there is no element here, or one that is leaving.
    u32 opened = 0;            ///< Of something modal: the one with the highest number was opened last.
    bool is_dirty = false;     ///< See Tree::dirty()
    bool is_new_text = false;  ///< It has to be measured.

    // The result of the layout
    /// The widths and heights that are possible: all in one line, whole words, the smallest letters
    struct Wish {
        f32 natural = 0.0F;
        f32 smallest = 0.0F;
        f32 tight = 0.0F;
    };
    std::array<Wish, 2> wish{};
    vec2f size{0.0F};
    vec2f pos{0.0F};               ///< Of its upper left corner, from the one of its parent. The keys x and y are not in it.
    f32 known_height = -1.0F;      ///< That does not depend on the content, below 0 when there is none
    f32 text_height = -1.0F;       ///< Its text has to fit into this height with its padding, below 0 when it can have any
    f32 ratio = 0.0F;              ///< Of width to height, when one side follows from the other
    bool waits_for_ratio = false;  ///< Its box gets this ratio when both sides are known.
    u32 line = 0;                  ///< Of a grid or a wrapped row
    u16 font = 0;                  // With what it has from its parents
    bool bold = false;
    f32 font_size = 20.0F;
    /// What a scroll area can show goes from here to there, seen from its upper left corner.
    vec2f content_begin{0.0F};
    vec2f content_end{0.0F};
    vec2f scrolled{0.0F};         ///< So far this is moved to the left and up.
    bool is_at_beginning = true;  ///< The next layout moves it to where an area begins.
    f32 zoom = 1.0F;              ///< Everything in it is so much larger.

    // How the player has seen it last, see Stage
    Box box{};
    bool was_painted = false;
    bool is_hovered = false;           ///< The player points at it, or at something in it.
    bool needs_painting = false;       ///< Of a screen: something in it looks different. Of the root: everything
    std::unique_ptr<Motion> motion{};  ///< Nothing as long as it has never moved

    /// Behind its siblings. All others stand alone: nothing around them changes because of them.
    [[nodiscard]] bool isInFlow() const { return spec.place.at == At::FLOW; }
    [[nodiscard]] bool scrolls(int axis) const { return spec.place.scroll == Scroll::FREE || spec.place.scroll == (axis == 0 ? Scroll::X : Scroll::Y); }
    // The least and the most that `scrolled` can be. An area that moves in all directions keeps the middle of what is seen in its content.
    [[nodiscard]] vec2f scrollBegin() const { return spec.place.scroll == Scroll::FREE ? content_begin - size * 0.5F / zoom : content_begin; }
    [[nodiscard]] vec2f scrollEnd() const {
        return glm::max(scrollBegin(), spec.place.scroll == Scroll::FREE ? content_end - size * 0.5F / zoom : content_end - size);
    }
};

/// The elements on the screen. The core in Lua says which there are, and what is different.
class Tree final {
  public:
    MLE_NO_COPY_MOVE(Tree)
    static constexpr u32 ROOT = 0;  ///< The whole screen

    Tree();

    u32 create(u32 parent, u32 birth);
    /// Returns whether something is different.
    bool apply(u32 node, Spec spec);
    /// From now on these are its children, in this order.
    void order(u32 parent, std::span<const u32> children);
    /// With everything in it. One with an `exit` stays until finish(), but nobody finds it any more, and it takes no room.
    void remove(u32 node);
    /// The `exit` of this one is over.
    void finish(u32 node);
    /// This screen was opened again: what is modal in it lies over everything else.
    void raise(u32 node);

    [[nodiscard]] Node& operator[](u32 node) { return nodes_[node]; }
    [[nodiscard]] const Node& operator[](u32 node) const { return nodes_[node]; }
    [[nodiscard]] Id idOf(u32 node) const { return node == NONE ? Id{} : Id{node, nodes_[node].birth}; }
    /// Whether it is still there. One that is leaving is not.
    [[nodiscard]] bool has(Id id) const { return id.node < nodes_.size() && id.birth != 0 && nodes_[id.node].birth == id.birth; }
    /// The element around this one, if it is in the same modal, otherwise NONE
    [[nodiscard]] u32 around(u32 node) const { return nodes_[node].spec.place.modal ? NONE : nodes_[node].parent; }
    /// The nearest one from this one outwards, up to the modal, that has one of these
    [[nodiscard]] u32 nearestWith(Id id, HandlerFlags handlers, bool or_field = false) const;
    /// It, or something around it
    [[nodiscard]] bool isDisabled(u32 node) const;
    /// This element, or it is in that one
    [[nodiscard]] bool isInside(u32 node, u32 area) const;
    /// All elements that were born later have a higher number.
    [[nodiscard]] u32 newestBirth() const { return newest_birth_; }
    [[nodiscard]] u32 size() const { return as<u32>(nodes_.size()); }               ///< All numbers are below this one.
    [[nodiscard]] usize count() const { return nodes_.size() - free_.size() - 1; }  ///< Without the root

    /// The layout of an element is not right any more, because of what is in it.
    void touch(u32 node);
    /// The elements that have to be laid out again, with everything in them, if they still have Node::is_dirty.
    [[nodiscard]] std::span<const u32> dirty() const { return dirty_; }
    void forgetDirty() { dirty_.clear(); }

    /// Its screen looks different now.
    void repaint(u32 node);
    [[nodiscard]] bool needsPainting() const { return needs_painting_; }
    void forgetPainting() { needs_painting_ = false; }

  private:
    /// The same because of its own size or place
    void touchPlace(u32 node);
    void unlink(u32 node);
    void markAsLeaving(u32 node);
    void destroy(u32 node);

  private:
    std::vector<Node> nodes_;
    std::vector<u32> free_;
    std::vector<u32> dirty_;
    bool needs_painting_ = false;
    u32 newest_birth_ = 0;
    u32 last_opened_ = 0;
};
}  // namespace mle::ui
