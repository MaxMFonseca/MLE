#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Choice.h"
#include "Directions.h"
#include "Dragging.h"
#include "Field.h"
#include "Scrolling.h"
#include "Stage.h"
#include "Tree.h"
#include "View.h"
#include "mle/input/Input.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class LuaCore;

/// The hand of the player: which element he points at with the mouse, or has chosen with keys or a pad, and what happens when he presses
/// something. There is one pointed element for all devices.
///
/// Whatever calls a handler can change everything, so between two calls it only keeps an Id, and looks whether that is still there.
class Pointing final {
  public:
    MLE_NO_COPY_MOVE(Pointing)

    struct CreateInfo {
        Tree* tree = nullptr;
        Stage* stage = nullptr;
        LuaCore* core = nullptr;
        Scrolling* scrolling = nullptr;
        Field* field = nullptr;
        Views* views = nullptr;
        std::function<void()> refresh{};  ///< Brings the stage up to date, so that a press finds what is there now.
    };
    using CI = CreateInfo;

    explicit Pointing(CI ci) :
        ci_(std::move(ci)),
        tree_(*ci_.tree),
        directions_(tree_),
        choice_(tree_, directions_),
        dragging_(tree_, *ci_.core) {}

    /// One of the mouse, or one that is for an action of the game. Marks it as consumed when the game must not have it. units: in one pixel
    void handle(input::Event& event, f32 units);
    /// The presses of the context `ui` since the last call, and the sticks
    void update(f32 dt, f32 units);
    /// Enter has ended this text field.
    void submit(Id field) { actOutwards(field, "ui.accept"); }
    /// The player has written something.
    void noteAct() { has_acted_ = true; }
    /// Something on the stage has changed: finds out what is pointed at now.
    void choose();
    /// The same because the player has another device in his hands
    [[nodiscard]] bool hasToChoose() const { return has_to_choose_; }
    /// Something modal that opens after this was not opened by the player.
    void endTurn() { has_acted_ = false; }

    /// Tells the views where the mouse is.
    void showViews() const;

    /// The game does not get a press that comes now.
    [[nodiscard]] bool isOverUi() const;
    /// The mouse or a pad holds something.
    [[nodiscard]] bool isPulling() const { return press_.kind > Press::Kind::OUTSIDE || dragging_.isActive(); }
    /// Something modal does not take a press yet, because the game has just opened it.
    [[nodiscard]] bool isGuarding() const { return guard_ > 0.0F; }
    /// For the stage
    [[nodiscard]] Stage::Player player() const;
    [[nodiscard]] Id pointed() const { return pointed_; }
    /// What the mouse would point at there
    [[nodiscard]] Id findControl(vec2f point) const;

    struct TooltipOwner {
        Id id{};
        bool is_cut = false;  ///< It has no tooltip, but the end of its text cannot be seen.
    };
    /// Whose tooltip can be shown now
    [[nodiscard]] TooltipOwner tooltipOwner() const;

  private:
    /// What the left mouse button does while it is down
    struct Press {
        enum class Kind : u8 {
            NOTHING,
            CLICK,    ///< `target` is clicked when it is let go there, or nothing is.
            OUTSIDE,  ///< Beside everything that is in the modal
            SLIDE,
            WRITE,  ///< Selects letters.
            BAR,    ///< Pulls the bar of the scroll area.
            PULL,   ///< Pulls what is in the scroll area.
            CARRY,  ///< Something hangs at the cursor.
        };
        Kind kind = Kind::NOTHING;
        Id from{};  ///< The highest element that was there. It can be a scroll area or a view too.
        Id target{};
        Id modal{};
        vec2f begin{0.0F};       ///< Where the mouse was
        vec2f last{0.0F};        ///< In the last event
        vec2f scrolled{0.0F};    ///< Where the area was
        int axis = 0;            ///< Of the bar
        bool is_double = false;  ///< WRITE: a word was chosen, and nobody has pulled the mouse since then.
    };
    struct Step {
        Id from{};
        Id to{};
        Direction direction = Direction::UP;
    };

    // Mouse
    void move(const input::Event& event);
    void press(input::Event& event);
    void release();
    void pressRight(input::Event& event);
    void releaseRight();
    void turnWheel(input::Event& event);
    /// The mouse holds nothing any more, and nothing is clicked.
    void cancel();
    /// It was moved so far that this is no click.
    void beginPulling();
    void slide(Id slider, bool is_done);
    void endSlide();
    /// Calls `on_outside` of what is modal.
    void sendOutside();
    void pull();
    /// The highest one that is a control, a scroll area or a view
    [[nodiscard]] Id findAny(vec2f point) const;
    /// Calls fn(item) for everything that the mouse can reach, from the highest to the lowest, until it returns true.
    void forReachable(auto&& fn) const;
    [[nodiscard]] const Stage::Item* findBar(vec2f point) const;
    /// Beside everything that is in the modal
    [[nodiscard]] bool isOutside(vec2f point) const;
    [[nodiscard]] Id viewAt(Id highest) const;

    // Keys and pads
    void readActions();
    void press(std::string_view action);
    /// A click with a key: it begins a field, picks something up, or calls on_click.
    void accept();
    /// The same with the right button
    void alt();
    void step(Direction direction, std::string_view action);
    void turnPage(bool up);
    void go(u32 to);
    void useStick(f32 dt);
    /// Asks the handler of an element for this action. Returns whether it has one.
    bool act(Id id, std::string_view action);
    /// The same for this one, and then for everything around it
    bool actOutwards(Id from, std::string_view action);
    /// Everything else in the modal, the last painted first
    bool actElsewhere(std::string_view action);
    void useActionsOfGame(input::Event& event);
    /// The elements in the modal with this handler, the last painted first
    [[nodiscard]] std::vector<Id> withHandler(HandlerFlagBits handler) const;

    // Both
    void useKeys(bool uses_keys);
    void point(Id id);
    void changeModal(u32 modal);
    void chooseWithKeys(u32 modal, bool is_other_modal);
    [[nodiscard]] u32 modal() const;  ///< NONE when there is none
    /// It takes no accept and no click yet.
    [[nodiscard]] bool isGuarded() const;

    void pickUp(u32 node);
    void letGo();
    void putBack();
    void carry();

  private:
    CI ci_;
    Tree& tree_;
    Directions directions_;
    Choice choice_;
    Dragging dragging_;

    bool uses_keys_ = true;
    bool has_to_choose_ = false;
    bool used_gamepad_ = false;
    bool has_acted_ = false;  // In this turn. What opens then was opened by the player.
    vec2f cursor_{0.0F};      // In units
    vec2f moved_{0.0F};       // Pixels, since keys were used
    bool is_inside_ = false;

    Id pointed_{};
    Press press_{};
    Id right_target_{};
    bool is_right_outside_ = false;
    bool has_dropped_ = false;
    Id followed_{};  // The stick has moved this area, and what is chosen has to stay visible.

    Step last_step_{};
    Id last_modal_{};
    u32 newest_modal_ = 0;  // Node::opened
    f32 guard_ = 0.0F;      // Seconds

    struct Action {
        std::string name;
        const input::Action* state = nullptr;
    };
    std::vector<Action> actions_;  // Of the context `ui`, without the axes
    std::optional<u32> actions_version_{};
    std::optional<input::ContextHnd> context_{};  // As long as something modal is open
};
}  // namespace mle::ui
