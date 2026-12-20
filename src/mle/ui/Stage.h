#pragma once

#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "Box.h"
#include "Spec.h"
#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// What is on the screen right now: all elements with their looks and places of this moment, in the order in which they are painted. It moves
/// what moves. Whoever draws the UI goes through parts() and their items, and the input looks here what is under the mouse.
class Stage final {
  public:
    MLE_NO_COPY_MOVE(Stage)

    /// A scroll area: what is outside of its box is cut off, and what is beyond its round corners.
    struct Clip {
        Box box{};
        Box seen{};         ///< The part of the box that the areas around it do not cut off
        f32 radius = 0.0F;  ///< In units of the screen
        u32 outer = 0;      ///< The one that this area is in. It cuts off too.
    };
    struct Item {
        enum class Kind : u8 {
            COVER,    ///< The color behind something modal, over all other parts: `look.background`
            ELEMENT,  ///< Without its children, they come next.
            BAR,      ///< Shows how far the element is scrolled, and lies over what is in it. Its color is the one of the theme.
            RING,     ///< Around the element that keys and pad have chosen. Its color too.
        };
        Kind kind = Kind::ELEMENT;
        bool has_input = true;  ///< Not when it is leaving. And not in the world, because only a camera knows where that is.
        u32 world = NONE;       ///< The element with a place in the world that it is in, or that it is. Its box begins at the corner of the screen then.
        u32 letters = 0;        ///< So many of its letters are there.
        u32 clip = 0;           ///< Its place in Part::clips
        u32 inner_clip = 0;     ///< The same for what is in it, like its text
        Id id{};
        Look look{};  ///< With states and movement, and with what it has from its parents: `color`, `opacity`, and the `radius` of "fill"
        Box box{};    ///< The lengths of the look belong to Box::scale.
        Box seen{};   ///< The part that no scroll area cuts off
    };
    /// A screen, something modal in it, the tooltip, or what hangs at the cursor. They lie on each other.
    struct Part {
        enum class Kind : u8 { SCREEN, MODAL, TOOLTIP, DRAGGED };
        Kind kind = Kind::SCREEN;
        bool is_leaving = false;
        bool is_moving = false;   ///< It looks different in the next update.
        bool is_swaying = false;  ///< The same only because of a `loop`
        bool is_at_cursor = false;
        u32 version = 0;  ///< Another number whenever something in it looks different
        Id id{};          ///< Of its first element
        std::vector<Item> items{};
        std::vector<Clip> clips{};  ///< The first one is everything.

        [[nodiscard]] const Item* find(u32 node) const;
    };

    /// What the player does
    struct Player {
        bool uses_keys = false;
        vec2f cursor{0.0F};  ///< In units
        Id pointed{};
        Id pressed{};  ///< The held button will call this one.
        Id dragged{};
        vec2f grab{0.0F};  ///< This point of `dragged` hangs at `carried_to`, in units of the screen.
        f32 drag_scale = 1.0F;
        vec2f carried_to{0.0F};
        Id tooltip{};
        Id tooltip_owner{};

        bool operator==(const Player&) const = default;
    };

    explicit Stage(Tree& tree) :
        tree_(&tree) {}

    /// Paints every screen again in which something is different or moves, dt seconds later. Returns whether there was one, or one is gone.
    bool update(const Player& player, vec2f screen, f32 dt);
    /// How see-through something `disabled` is
    void setDisabled(f32 opacity);

    /// From the lowest to the highest
    [[nodiscard]] std::span<const Part* const> parts() const { return parts_; }
    /// The one that was opened last. Only what is in it gets input. nullptr when there is none.
    [[nodiscard]] const Part* modal() const { return modal_; }

    [[nodiscard]] bool isMoving() const { return is_moving_; }
    [[nodiscard]] bool isSwaying() const { return is_swaying_; }
    /// Something in it goes on with its `enter`, or something around it.
    [[nodiscard]] bool isEntering(u32 node) const;

    /// Elements whose `on_typed` has to be called now. Each one comes once.
    [[nodiscard]] std::vector<Id> takeTyped() { return std::exchange(typed_, {}); }

  private:
    struct Screen {
        u32 node = NONE;
        usize count = 0;  // Of the parts that are used. The others keep their memory for the next time.
        std::vector<Part> parts{};
        vec2f place{0.0F};  // Of a tooltip. It fades there when it does not explain anything any more.
    };
    /// What an element has from everything around it
    struct Around {
        Box box{};
        f32 border = 0.0F;
        f32 radius = 0.0F;
        f32 opacity = 1.0F;
        u32 color = WHITE;
        u32 clip = 0;
        bool is_hovered = false;
        bool is_pressed = false;
        bool is_disabled = false;
        bool is_leaving = false;
        u32 world = NONE;
    };
    struct Later {
        u32 node = NONE;
        Around around;
    };

    void paint(Screen& screen);
    Part& addPart(Screen& screen, Part::Kind kind, u32 node);
    void visit(u32 n, Around around);
    void visitChildren(u32 n, const Around& around);
    [[nodiscard]] Look lookOf(u32 n, const Around& around);
    [[nodiscard]] Box boxFor(u32 n, const Look& look, const Around& around) const;
    [[nodiscard]] vec2f besideOwner(vec2f size) const;
    void repaintFor(const Player& before);
    void markHovered();
    void sortParts();

  private:
    Tree* tree_;
    f32 disabled_ = 1.0F;

    std::vector<Screen> screens_;
    Screen dragged_;
    std::vector<const Part*> parts_;
    const Part* modal_ = nullptr;
    bool is_moving_ = false;
    bool is_swaying_ = false;
    u32 version_ = 0;
    Box pointed_{};  // Of the last update

    // While it paints
    Player player_;
    vec2f screen_{0.0F};
    f32 dt_ = 0.0F;
    Part* part_ = nullptr;
    vec2f tooltip_place_{0.0F};
    std::vector<Later> later_;  // Something modal in the screen that is painted right now
    std::vector<u32> hovered_;  // The pointed element and everything around it, up to the modal
    std::vector<u32> gone_;     // Elements whose `exit` is over
    std::vector<Id> typed_;
};

/// The bar at the edge of a scroll area. Nothing when it cannot move in this direction, or in all of them.
[[nodiscard]] std::optional<Box> scrollBar(const Node& area, int axis);
}  // namespace mle::ui
