#pragma once

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>

#include <array>
#include <vector>

#include "mle/math/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// All gamepads together are the one of the player: they can be plugged in and out at any time, and each of them works.
/// Part of Window, which hands it the events of SDL. What changes goes to Input.
class Gamepads final {
  public:
    MLE_NO_COPY_MOVE(Gamepads)

    Gamepads() = default;
    ~Gamepads() = default;

    void handle(const SDL_Event& event);
    /// While another window has the focus, sticks and triggers do nothing. When it comes back, Input hears where they are.
    void setFocus(bool focused);
    /// Before SDL stops.
    void close();

    /// See Input::rumble().
    void rumble(f32 low, f32 high, f32 seconds) const;

  private:
    struct Pad {
        SDL_JoystickID id = 0;
        SDL_Gamepad* hnd = nullptr;
        u32 buttons = 0;  // One bit for each SDL_GamepadButton.
        std::array<f32, SDL_GAMEPAD_AXIS_COUNT> axes{};
    };

    /// Labels are for the gamepad that was used last.
    void use(const Pad& pad);
    /// Tells Input what is different now for all of them together.
    void pushChanges();

  private:
    std::vector<Pad> pads_;
    SDL_JoystickID used_ = 0;
    bool has_focus_ = true;

    // What Input knows.
    u32 buttons_ = 0;
    std::array<vec2f, 4> axes_{};  // In the order of the sources: both triggers, both sticks.
};
}  // namespace mle
