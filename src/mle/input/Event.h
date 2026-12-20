#pragma once

#include <string>

#include "Source.h"
#include "mle/math/Types.h"
#include "mle/utils/Archive.h"
#include "mle/utils/Flags.h"

namespace mle::input {
MLE_FLAGS_BEGIN(KeyMod, u8)
MLE_FLAG(KeyMod, SHIFT)
MLE_FLAG(KeyMod, CTRL)
MLE_FLAG(KeyMod, ALT)
MLE_FLAG(KeyMod, SUPER)
MLE_FLAGS_END(KeyMod);

enum class EventType : u8 {
    PRESS,        ///< A key or button went down.
    REPEAT,       ///< The system repeats a key that is held, for text fields.
    RELEASE,      ///< Without a source: everything is released, for example because another window has the focus. Those of what was held come next.
    AXIS,         ///< A stick or trigger has another value, or the wheel was turned.
    CURSOR,       ///< The mouse was moved.
    TEXT,         ///< Text was typed. Its keys come as events of their own.
    COMPOSITION,  ///< An input method shows other text that is not typed yet. An empty one is the end.
};

/// One thing the player did.
///
/// It comes once, however it can be used: turning the wheel is an AXIS of WHEEL and no PRESS of WHEEL_UP, and the same goes for sticks and triggers.
struct Event {
    EventType type{};
    bool consumed = false;  ///< Somebody has used it. It means nothing to everybody after that.
    bool inside = true;     ///< CURSOR: false when it has left the window.
    KeyModFlags mods{};     ///< The modifiers held at that time.
    Source source = Source::NONE;
    char32 letter = 0;  ///< PRESS and REPEAT of a key: what it writes in the current layout without modifiers, for shortcuts like Ctrl+C.
    vec2f cursor{};     ///< Where the mouse was, in pixels.
    /// AXIS: the value. CURSOR: the movement in pixels, down is positive. PRESS of a mouse button: x is 2 for a double click.
    /// COMPOSITION: x is the character the caret is at, or -1, and y how many from there on the input method is changing.
    vec2f value{};
    std::string text{};  ///< TEXT and COMPOSITION, in UTF-8.

    void fields(this auto& self, auto& archive) {
        archive(atMost(self.type, EventType::COMPOSITION), self.inside, self.mods, self.source, self.letter, self.cursor, self.value, self.text);
    }
};
}  // namespace mle::input
