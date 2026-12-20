#include "Keyboard.h"

#include <algorithm>
#include <ranges>
#include <utility>

#include "mle/input/Input.h"

namespace mle {
using input::EventType;
using input::Source;

void Keyboard::handle(const SDL_KeyboardEvent& key) {
    const auto place = key.scancode != SDL_SCANCODE_UNKNOWN ? as<Source>(key.scancode) : as<Source>(std::to_underlying(Source::SYSTEM_KEY) + key.raw);
    const Source source = held_.try_emplace(place, input::keySource(place, key.key)).first->second;
    if (!key.down) {
        held_.erase(place);
        if (std::ranges::contains(held_ | std::views::values, source)) {
            return;  // Two keys can be the same one for the layout, and the other is still down.
        }
    }

    input::KeyModFlags mods;
    mods.set(input::KeyModFlagBits::SHIFT, (key.mod & SDL_KMOD_SHIFT) != 0);
    mods.set(input::KeyModFlagBits::CTRL, (key.mod & SDL_KMOD_CTRL) != 0);
    mods.set(input::KeyModFlagBits::ALT, (key.mod & SDL_KMOD_ALT) != 0);
    mods.set(input::KeyModFlagBits::SUPER, (key.mod & SDL_KMOD_GUI) != 0);
    // The others are keys like Enter and F1, which write nothing.
    const bool writes = key.key >= SDLK_SPACE && key.key != SDLK_DELETE && (key.key & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)) == 0;
    Input::i().push({.type = !key.down ? EventType::RELEASE : (key.repeat ? EventType::REPEAT : EventType::PRESS),
                     .mods = mods,
                     .source = source,
                     .letter = writes ? as<char32>(key.key) : 0});
}
}  // namespace mle
