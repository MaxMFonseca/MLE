#pragma once

#include <SDL3/SDL_events.h>

#include <map>

#include "mle/input/Source.h"
#include "mle/utils/Utils.h"

namespace mle {
/// Part of Window, which hands it the keys of SDL. What the player does with them goes to Input.
class Keyboard final {
  public:
    MLE_NO_COPY_MOVE(Keyboard)

    Keyboard() = default;
    ~Keyboard() = default;

    void handle(const SDL_KeyboardEvent& key);
    /// Another window has the focus, and Input releases everything.
    void forgetHeld() { held_.clear(); }

  private:
    std::map<input::Source, input::Source> held_;  // By their place. The layout can change before they are released.
};
}  // namespace mle
