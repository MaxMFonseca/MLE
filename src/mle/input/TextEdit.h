#pragma once

#include <algorithm>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Event.h"

namespace mle::input {
/// What a text field has made of an event.
enum class Reaction : u8 {
    NOTHING,    ///< The event is not for text fields.
    USED,       ///< Everything looks as before: a letter that comes again as TEXT, or an arrow at the end of the text.
    MOVED,      ///< The caret, the selection or the composition is another one.
    CHANGED,    ///< The text is another one.
    SUBMITTED,  ///< The player is done.
    CANCELLED,  ///< The player does not want it.
};

/// Without Num Lock the keypad has arrows and more.
[[nodiscard]] Source withoutNumLock(const Event& event);
/// Where the character that ends at a position begins, with everything that belongs to it
[[nodiscard]] usize previous(std::string_view text, usize position);

/// The text of one input field with caret, selection, undo and clipboard. It draws nothing and listens to nobody:
///
/// if (!event.consumed) {  // While the field has the focus.
///     const Reaction reaction = edit.handle(event);
///     event.consumed = reaction != Reaction::NOTHING;
/// }
///
/// A position is a byte in text(), and always between two characters as people see them: an accent belongs to the letter before it.
class TextEdit final {
  public:
    struct CreateInfo {
        bool multi_line = false;                              ///< Enter begins a new line, and Ctrl+Enter submits.
        usize max_chars = std::numeric_limits<usize>::max();  ///< In Unicode characters. An emoji can have several of them.
        std::function<bool(char32)> accepts{};                ///< Leaves other characters out, for example letters in a field for a number.
    };
    using CI = CreateInfo;

    TextEdit() = default;
    explicit TextEdit(CI ci) :
        ci_(std::move(ci)) {}

    Reaction handle(const Event& event);

    [[nodiscard]] const std::string& text() const { return text_; }
    /// Another text, with the caret at its end. Undo does not go back to the one before.
    void setText(std::string_view text);
    /// Writes over the selection, as much as the limits allow. False when that is nothing.
    bool insert(std::string_view text) { return write(text, Kind::OTHER); }

    [[nodiscard]] usize caret() const { return caret_; }
    /// The other end of the selection, or the caret when nothing is selected.
    [[nodiscard]] usize anchor() const { return anchor_; }
    [[nodiscard]] std::string_view selectedText() const;
    /// For the mouse, and for lines that only the layout knows. The anchor stays where it is when this selects.
    void setCaret(usize position, bool select = false);
    /// For a double click.
    void selectWord(usize position);

    /// Text of an input method that is not in text() yet. It belongs in place of the selection.
    [[nodiscard]] const std::string& composition() const { return composition_; }
    /// The caret in it. From there to the mark is what the input method is changing, for example one of several words in Japanese.
    [[nodiscard]] usize compositionCaret() const { return composition_caret_; }
    [[nodiscard]] usize compositionMark() const { return composition_mark_; }
    /// Makes it a part of the text, for a field that loses the focus. Then call Input::stopText(), or the input method goes on in the next field.
    /// False when there was none.
    bool keepComposition() { return write(takeComposition(), Kind::TYPED); }

  private:
    enum class Kind : u8 { TYPED, ERASED_BACKWARD, ERASED_FORWARD, OTHER };

    /// One step of undo: at this place, a text was replaced by another one.
    struct Step {
        Kind kind{};
        usize position = 0;
        std::string removed{};
        std::string inserted{};
        usize caret = 0;  // Before it.
        usize anchor = 0;
    };

    Reaction handleKey(const Event& event);
    Reaction handleShortcut(char32 letter, bool shift);
    Reaction compose(const Event& event);
    /// Nothing is left of it here.
    std::string takeComposition() {
        composition_caret_ = 0;
        composition_mark_ = 0;
        return std::exchange(composition_, {});
    }

    [[nodiscard]] usize selectionStart() const { return std::min(caret_, anchor_); }
    [[nodiscard]] usize selectionEnd() const { return std::max(caret_, anchor_); }
    [[nodiscard]] usize lineStart(usize position) const;
    [[nodiscard]] usize lineEnd(usize position) const;

    Reaction move(usize to, bool select);
    Reaction moveLine(bool down, bool select);
    /// Erases the selection, or everything up to the position when there is none.
    Reaction erase(usize to, Kind kind);
    /// What the field takes of a text, in UTF-32.
    [[nodiscard]] std::u32string filter(std::string_view text) const;
    bool write(std::string_view text, Kind kind);
    /// Changes the text. Nothing else does, apart from undo, redo and setText().
    void replace(usize begin, usize end, std::string_view text, Kind kind);
    /// Makes one step of the last one and this one, if they belong together.
    bool merge(const Step& step);
    Reaction undo();
    Reaction redo();
    void copy() const;
    Reaction paste();

  private:
    CI ci_;
    std::string text_;  // Always valid UTF-8.
    usize caret_ = 0;
    usize anchor_ = 0;
    std::optional<usize> column_;  // Where up and down started, because lines on the way can be shorter.

    std::string composition_;
    usize composition_caret_ = 0;
    usize composition_mark_ = 0;

    std::vector<Step> steps_;
    usize done_ = 0;        // The steps after these can be done again.
    bool merging_ = false;  // Nothing has happened since the last step.
};
}  // namespace mle::input
