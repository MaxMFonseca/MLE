#pragma once

#include <SDL3/SDL_events.h>

#include "TestUtils.h"

/// What SDL says about a key: where it is, and what the layout has made of it.
inline SDL_Event keyEvent(bool down, SDL_Scancode place, SDL_Keycode meaning, SDL_Keymod mod = SDL_KMOD_NONE, u16 raw = 0) {
    SDL_Event event{.type = as<u32>(down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP)};
    event.key.scancode = place;
    event.key.key = meaning;
    event.key.mod = mod;
    event.key.raw = raw;
    event.key.down = down;
    return event;
}
