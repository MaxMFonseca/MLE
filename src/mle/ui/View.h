#pragma once

#include <sol/sol.hpp>
#include <string_view>
#include <vector>

#include "Tree.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class LuaCore;
class Stage;

/// An element with the key `view`, which others draw, and what the player does with it. See UI::view().
struct View {
    vec2f size{0.0F};   ///< In units
    vec2f mouse{0.0F};  ///< In units from its upper left corner, as long as it is `pointed` or `held`
    vec2u pixels{0};
    vec2f pulled{0.0F};  ///< In this turn, in units: by the mouse while its button is held, or by the right stick
    f32 wheel = 0.0F;    ///< In this turn, in steps. Up is positive.
    bool pointed = false;
    bool held = false;   ///< The mouse button was pressed on it and is still down.
    sol::object data{};  ///< `view_data`
};

/// All of them that can be seen
class Views final {
  public:
    MLE_NO_COPY_MOVE(Views)

    explicit Views(const Tree& tree) :
        tree_(&tree) {}

    /// Of several with this name it is the first one. nullptr when there is none.
    [[nodiscard]] const View* find(std::string_view name, LuaCore& core);

    /// After the stage has changed. pixels: in one unit
    void collect(const Stage& stage, f32 pixels);
    /// On which view the mouse is, and on which one its button was pressed
    void point(Id pointed, Id held, vec2f cursor);
    /// The game has seen what was pulled and turned so far.
    void forget();
    void pull(Id view, vec2f units);
    void wheel(Id view, f32 steps);
    /// The first one in something modal
    [[nodiscard]] Id firstIn(u32 modal) const;

  private:
    struct Seen {
        Id id{};
        View view{};
    };
    [[nodiscard]] Seen* find(Id id);

  private:
    const Tree* tree_;
    std::vector<Seen> views_;  // In the order in which they are painted
    std::vector<Seen> before_;
};
}  // namespace mle::ui
