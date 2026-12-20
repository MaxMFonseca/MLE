#pragma once

#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ActionFile.h"

namespace mle {
class Input;
}  // namespace mle

namespace mle::input {
/// What an action did in this update, or in the whole turn after Input::end().
struct Action {
    ActionType type = ActionType::BUTTON;
    u32 presses = 0;    ///< How often a button went down. With `repeats` also again and again while it is held.
    u32 releases = 0;   ///< How often it was let go, or has lost its context or the window.
    bool down = false;  ///< Any key of a button is held at the end of the update.
    f32 held_s = 0.0F;  ///< For how long it is down now. In the update of its release: for how long it was.
    f32 value = 0.0F;   ///< An axis from -1 to 1, or how far the wheel was turned. 1 for a button that is down.
    vec2f axis{};       ///< An axis2, never longer than 1. x is positive to the right, y is positive up. The mouse tells pixels.

    [[nodiscard]] bool pressed() const { return presses > 0; }
    [[nodiscard]] bool released() const { return releases > 0; }
};

enum class Context : u8 {
    SHARED,     ///< What it has no binding for goes to the ones below.
    EXCLUSIVE,  ///< The ones below get nothing.
};

/// Keeps a context active, see Input::pushContext().
class ContextHnd final {
  public:
    MLE_NO_COPY(ContextHnd)

    ContextHnd() = default;
    ContextHnd(ContextHnd&& other) noexcept :
        id_(std::exchange(other.id_, 0)) {}
    ContextHnd& operator=(ContextHnd&& other) noexcept {
        std::swap(id_, other.id_);
        other.reset();
        return *this;
    }
    ~ContextHnd() { reset(); }

    void reset();

  private:
    friend class mle::Input;
    explicit ContextHnd(u32 id) :
        id_(id) {}

    u32 id_ = 0;
};

/// All actions, and who gets what. A part of Input, which says what the player does and has the functions for the game.
///
/// A key goes to the topmost context with a binding for it. A button has it from the press to the release. An axis has no memory: in each
/// update it is what is held now.
class Actions final {
  public:
    MLE_NO_COPY_MOVE(Actions)

    Actions();
    ~Actions();

    void setLua(Lua* lua) { lua_ = lua; }
    Result load(const std::string& module);
    void reload(std::span<const std::string> files);

    /// The reference stays valid.
    [[nodiscard]] const Action& get(std::string_view name);
    [[nodiscard]] std::vector<std::string> names(std::string_view context);
    /// Empty when a file has this action, otherwise a message that says which name could be meant.
    [[nodiscard]] std::string whyMissing(std::string_view name) const;

    [[nodiscard]] std::vector<Binding> bindings(std::string_view name);
    Result rebind(std::string_view name, usize slot, std::string_view binding);
    Result reset(std::string_view name);
    [[nodiscard]] std::vector<std::string> conflicts(std::string_view name);
    /// A press of this source would press this button if its context was the topmost one.
    [[nodiscard]] bool isFor(Source source, KeyModFlags held, std::string_view name);
    /// Another number whenever a binding is another one.
    [[nodiscard]] u32 version() const { return version_; }

    [[nodiscard]] u32 push(std::string_view context, Context kind);
    void pop(u32 id);

    // An update goes through these in this order.
    void begin();
    /// For everything that was held before this update, with the modifiers of its press.
    void keep(Source source, KeyModFlags mods);
    void press(Source source, KeyModFlags mods);
    void release(Source source);
    /// Where a stick or trigger is now, or how far the wheel or the mouse has moved.
    void move(Source source, KeyModFlags mods, vec2f amount);
    void end(f32 dt);

    /// After the last update of a turn, see Input::end().
    void endTurn();

  private:
    struct Way;
    struct Entry;
    /// Bindings that get the same press.
    struct Group {
        u32 layer = 0;
        i32 mods = 0;  // How many
        auto operator<=>(const Group&) const = default;
    };
    struct Pushed {
        u32 id;
        std::string context;
        Context kind;
    };

    Result readFiles();
    Entry& find(std::string_view name);
    void bind(Entry& entry, const std::vector<Binding>& bindings);

    void arrange();
    [[nodiscard]] u32 layerOf(std::string_view context) const;
    static void letGo(Entry& entry);

    [[nodiscard]] Group winnerOf(Source source, KeyModFlags held) const;
    template <typename Fn>
    void give(Source source, KeyModFlags held, const Fn& fn);

  private:
    Lua* lua_ = nullptr;
    std::vector<std::string> modules_;
    std::map<std::string, std::unique_ptr<Entry>, std::less<>> entries_;  // They are never removed, because the game has references.
    std::vector<Pushed> pushed_;
    u32 version_ = 0;
};
}  // namespace mle::input
