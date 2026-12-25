#include "Gamepads.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

#include "mle/core/Logger.h"
#include "mle/input/Input.h"

namespace mle {
using input::EventType;
using input::Source;

void Gamepads::handle(const SDL_Event& event) {
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        SDL_Gamepad* hnd = SDL_OpenGamepad(event.gdevice.which);
        if (!hnd) {
            MLE_W("A gamepad does not open: {}", SDL_GetError());
            return;
        }
        MLE_I("Gamepad connected: {}", SDL_GetGamepadName(hnd));
        pads_.push_back({.id = event.gdevice.which, .hnd = hnd});
        if (pads_.size() == 1) {
            use(pads_.front());
        }
        return;
    }

    // The id is at the same place in all of these events.
    const auto pad = std::ranges::find(pads_, event.gdevice.which, &Pad::id);
    if (pad == pads_.end()) {
        return;
    }
    switch (event.type) {
        case SDL_EVENT_GAMEPAD_REMOVED:
            MLE_I("Gamepad disconnected: {}", SDL_GetGamepadName(pad->hnd));
            SDL_CloseGamepad(pad->hnd);
            pads_.erase(pad);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            pad->buttons |= 1U << event.gbutton.button;
            use(*pad);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            pad->buttons &= ~(1U << event.gbutton.button);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            const f32 value = std::max(as<f32>(event.gaxis.value) / SDL_JOYSTICK_AXIS_MAX, -1.0F);
            pad->axes.at(event.gaxis.axis) = value;
            if (std::abs(value) > 0.5F) {  // An old stick never rests.
                use(*pad);
            }
            break;
        }
        default:
            return;
    }
    pushChanges();
}

void Gamepads::setFocus(bool focused) {
    has_focus_ = focused;
    for (vec2f& known : axes_) {
        known = known == vec2f{} ? known : vec2f{2.0F};  // No stick is ever there, so Input hears of it again.
    }
    pushChanges();
}

void Gamepads::close() {
    for (const Pad& pad : pads_) {
        SDL_CloseGamepad(pad.hnd);
    }
    pads_.clear();
}

void Gamepads::use(const Pad& pad) {
    used_ = pad.id;
    if (const auto type = SDL_GetGamepadType(pad.hnd); type != Input::i().padType()) {
        Input::i().changeLabels(type);
    }
}

void Gamepads::pushChanges() {
    u32 buttons = 0;
    std::array<vec2f, 4> axes{};
    for (const Pad& pad : pads_) {
        buttons |= pad.buttons;
        const auto& a = pad.axes;
        const std::array<vec2f, 4> own = {
            vec2f{a[SDL_GAMEPAD_AXIS_LEFT_TRIGGER], 0.0F},
            vec2f{a[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER], 0.0F},
            vec2f{a[SDL_GAMEPAD_AXIS_LEFTX], -a[SDL_GAMEPAD_AXIS_LEFTY]},
            vec2f{a[SDL_GAMEPAD_AXIS_RIGHTX], -a[SDL_GAMEPAD_AXIS_RIGHTY]},
        };
        for (usize i = 0; i < axes.size(); ++i) {
            axes[i] = glm::length2(own[i]) > glm::length2(axes[i]) ? own[i] : axes[i];
        }
    }

    for (u32 changed = buttons ^ buttons_; changed != 0; changed &= changed - 1) {
        const u32 i = as<u32>(std::countr_zero(changed));
        const auto type = (buttons >> i & 1U) != 0 ? EventType::PRESS : EventType::RELEASE;
        Input::i().push({.type = type, .source = as<Source>(std::to_underlying(Source::PAD_A) + i)});
    }
    buttons_ = buttons;
    if (!has_focus_) {
        return;
    }
    for (u32 i = 0; i < axes.size(); ++i) {
        if (axes[i] != axes_[i]) {
            Input::i().push({.type = EventType::AXIS, .source = as<Source>(std::to_underlying(Source::PAD_LT) + i), .value = axes[i]});
        }
    }
    axes_ = axes;
}

void Gamepads::rumble(f32 low, f32 high, f32 seconds) const {
    const u32 ms = as<u32>(std::max(seconds, 0.0F) * 1000.0F);
    // For SDL, 0 milliseconds are without an end.
    const auto strength = [ms](f32 v) { return ms > 0 ? as<u16>(std::clamp(v, 0.0F, 1.0F) * std::numeric_limits<u16>::max()) : u16{0}; };
    if (const auto pad = std::ranges::find(pads_, used_, &Pad::id); pad != pads_.end()) {
        SDL_RumbleGamepad(pad->hnd, strength(low), strength(high), ms);  // Not every gamepad can do it.
    }
}
}  // namespace mle
