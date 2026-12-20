#pragma once

#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Actions.h"
#include "Recording.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Service.h"
#include "mle/core/Threads.h"
#include "mle/math/Types2D.h"

namespace mle {
/// What the player does. Everything is for the main thread. Each turn of the main loop goes like this:
///
/// Window::i().poll();     // pushes events
/// Input::i().begin();     // the events of this turn, in order
/// for (auto& event : Input::i().events()) {
///     event.consumed = event.consumed || edit.handle(event) != input::Reaction::NOTHING;
/// }
/// Input::i().update(dt);  // what nobody has consumed becomes actions. One for each step of the simulation: none, one or several
/// if (Input::i().action("game.dash").pressed()) { ... }
/// Input::i().end();       // for code that runs once in each turn
///
/// Who consumes a press also gets its release: there is one for each press, also when the window loses the focus.
class Input final {
    MLE_SERVICE(Input)

  public:
    struct Cursor {
        vec2f pos{};           ///< In pixels, from the top left corner of the window.
        vec2f movement{};      ///< In this turn. The only thing that counts in CursorMode::RELATIVE.
        bool inside = false;   ///< Inside the window.
        bool over_ui = false;  ///< Something of the UI is under it.
    };
    /// Gets a binding like "ctrl+s", or nothing when there is none.
    using CaptureFn = std::move_only_function<void(std::optional<std::string> binding)>;

    void init();
    void shutdown();

    /// The only way in, for the window, for tests and for replays. The event belongs to the next begin().
    void push(input::Event event);
    /// Starts a turn. What no update() has seen yet waits for the next one, so nothing gets lost in a turn without one.
    void begin();
    /// The actions of one step. Until then, others can consume its events. Several in one turn: the first one has the events.
    /// While the game stands still, call it once in each turn, or menus stand still too.
    void update(f32 dt);
    /// From here to the next update(), the actions have what all updates of this turn have counted together.
    void end() { actions_.endTurn(); }

    /// What happened in this turn.
    [[nodiscard]] std::span<input::Event> events() { return std::span{events_}.subspan(first_event_); }

    [[nodiscard]] const Cursor& cursor() const { return cursor_; }
    /// For the UI, in every turn after begin().
    void setOverUi(bool over_ui) { cursor_.over_ui = over_ui; }

    /// A key or button is down, or a stick or trigger is pushed that way. Not when somebody has consumed the press, until it is released and
    /// pressed again.
    [[nodiscard]] bool held(input::Source source) const;
    /// Where a stick or trigger is now, or how much the wheel or the mouse has moved in this turn. Up is positive. 0 when it was consumed.
    [[nodiscard]] vec2f value(input::Source source) const;

    /// Text is typed at this place of the window, in pixels: from now on there are TEXT and COMPOSITION events. For the field with the focus, in every turn.
    void startText(const Rectf& area) const;
    void stopText() const;

    /// Shakes the gamepad that was used last. The slow and the quick motor, 0 to 1.
    void rumble(f32 low, f32 high, f32 seconds) const;

    // Actions

    /// For the client, before the first file. nullptr when Lua stops.
    void setLua(Lua* lua);
    /// Reads the actions of a Lua module, see input::readActions(). It can replace single actions of the modules before it.
    /// An error when it does not work at all. Single mistakes are in the log, and the rest works.
    Result load(const std::string& module) { return actions_.load(module); }
    /// These files have changed, or Lua has loaded them again.
    void reload(std::span<const std::string> files) { actions_.reload(files); }

    /// "game.dash". The reference stays valid. A name that is in no file is an error in the log, and an action that is never pressed.
    [[nodiscard]] const input::Action& action(std::string_view name) {
        MLE_ASSERT_THREAD(MAIN);
        return actions_.get(name);
    }
    /// Empty when there is this action, otherwise a message that says which name could be meant.
    [[nodiscard]] std::string whyMissing(std::string_view action) const { return actions_.whyMissing(action); }
    /// Whether this one of events() presses a button of this action, also when no context has it at the moment. For a page that is closed with the
    /// key that has opened it.
    [[nodiscard]] bool isFor(const input::Event& event, std::string_view action);
    /// The actions of a context work as long as somebody has its handle. The new one is above all others, but "ui" stays
    /// above those of the game while a page is open. Only "engine" is always there.
    [[nodiscard]] input::ContextHnd pushContext(std::string_view name, input::Context kind = input::Context::SHARED);

    // For a screen where the player can change keys. Each action is also a CVar: input.game.dash

    /// In the order of the file.
    [[nodiscard]] std::vector<std::string> actions(std::string_view context) { return actions_.names(context); }
    /// The next press goes to this function and to nobody else. Escape, another window or 5 seconds without a press call it with nothing.
    /// A screen that closes says nullptr, then nobody waits any more.
    void capture(CaptureFn callback);
    /// An action has up to 8 bindings, and the first slot is 0. The binding "none" empties a slot.
    Result rebind(std::string_view action, usize slot, std::string_view binding) { return actions_.rebind(action, slot, binding); }
    /// The same for the first slot of its device: the gamepad, or keyboard and mouse.
    Result rebind(std::string_view action, std::string_view binding);
    /// Back to what the file says.
    Result reset(std::string_view action) { return actions_.reset(action); }
    /// Other actions of the same context with the same binding.
    [[nodiscard]] std::vector<std::string> conflicts(std::string_view action) { return actions_.conflicts(action); }

    /// What is written on a key or button for this player, see input::label().
    [[nodiscard]] std::string label(input::Source source) const { return input::label(source, pad_type_); }
    /// The first binding for the device that was used last: "Space" or "A"
    [[nodiscard]] std::string label(std::string_view action);
    /// The first key or button of the same binding, for a picture of it. NONE when it has no binding.
    [[nodiscard]] input::Source source(std::string_view action);
    /// Of every slot.
    [[nodiscard]] std::vector<std::string> labels(std::string_view action);
    /// What is in every slot, as rebind() takes it: "w a s d", "pad:a" or "none"
    [[nodiscard]] std::vector<std::string> bindings(std::string_view action);
    /// Another number whenever the text of a label can be another one.
    [[nodiscard]] u32 labelsVersion() const { return labels_version_ + actions_.version(); }
    [[nodiscard]] bool usesGamepad() const { return uses_gamepad_; }

    /// For the window: the keyboard has another layout, or the gamepad in use is another one.
    void changeLabels(SDL_GamepadType pad_type);
    [[nodiscard]] SDL_GamepadType padType() const { return pad_type_; }
    /// Whose pictures fit to the gamepad: "xbox", "playstation" or "nintendo".
    [[nodiscard]] std::string_view padKind() const { return input::padKind(pad_type_); }

    // Recordings are in the folder `recordings` of the user.

    /// Writes down the events of all updates from the next turn on, until it is called without a name.
    Result record(std::string_view name = {});
    /// Plays them again instead of what the player does. A turn can have only one update() then, or none. Escape ends it, and so does a call
    /// without a name.
    Result replay(std::string_view name = {});
    [[nodiscard]] bool replaying() const { return tape_ == Tape::REPLAYING; }

  private:
    friend class input::ContextHnd;
    static constexpr usize EARLIER = std::numeric_limits<usize>::max();

    /// A key or button that is down, or a stick or trigger that is not where it rests. A trigger can be here as both.
    struct Held {
        input::Source source;
        bool is_position = false;
        vec2f value{1.0F, 0.0F};
        input::KeyModFlags mods{};  // At the time of the press
        usize event = EARLIER;      // Index of the event that brought it here, when that was in this turn.
        bool consumed = false;
    };
    /// What an event means for the actions. The wheel and sticks are buttons too.
    struct Change {
        enum class Type : u8 { DOWN, UP, LOST, MOVED } type{};  // LOST is an UP that the player did not do, or without a source the focus.
        input::Source source = input::Source::NONE;
        usize event = 0;  // Of DOWN and MOVED
    };
    enum class Tape : u8 { OFF, RECORDING, REPLAYING };

    void accept(input::Event event);
    void acceptPosition(const input::Event& event);
    void acceptWheel(const input::Event& event);
    void change(input::Source source, bool down);
    void releaseAll();
    void endEvents();
    void useGamepad(bool gamepad);
    /// The first one for the device that was used last, or the first one at all.
    [[nodiscard]] input::Binding bindingInUse(std::string_view action);

    [[nodiscard]] const Held* find(input::Source source, bool is_position) const;
    [[nodiscard]] bool consumed(const Held& held) const { return held.event == EARLIER ? held.consumed : events_[held.event].consumed; }

    void runCapture(usize first_change);

    Result startTape(Tape tape, std::string_view name);
    Result stopTape();
    void runTape();

  private:
    std::vector<input::Event> pending_;
    std::vector<input::Event> events_;
    usize first_event_ = 0;        // Of this turn. The ones before it wait for an update().
    std::vector<Change> changes_;  // For the next update()
    std::vector<Held> held_;
    input::KeyModFlags mods_;
    Cursor cursor_;
    vec2f wheel_{};  // Turned, but not yet a whole notch. x is WHEEL_X.

    input::Actions actions_;

    CaptureFn capture_;
    f32 capture_s_ = 0.0F;
    input::Source capture_modifier_ = input::Source::NONE;  // Counts when it is released without another key.

    SDL_GamepadType pad_type_ = SDL_GAMEPAD_TYPE_UNKNOWN;
    bool uses_gamepad_ = false;
    vec2f mouse_moved_{};  // Since the gamepad was used
    u32 labels_version_ = 0;

    Tape tape_ = Tape::OFF;
    bool tape_starts_ = false;
    Path tape_path_;
    input::Recording recording_;
    usize played_ = 0;  // Updates
    std::unique_ptr<ConCmd> record_cmd_;
    std::unique_ptr<ConCmd> replay_cmd_;
};
}  // namespace mle
