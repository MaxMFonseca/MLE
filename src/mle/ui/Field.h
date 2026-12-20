#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Text.h"
#include "Tree.h"
#include "mle/input/TextEdit.h"
#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class Fonts;
class LuaCore;

/// The text field in which the player writes right now. There is one at most, all others only show their text.
///
/// Every change is told to `on_change`, and then the field shows what the table says: it can refuse a letter, or write all of them large.
class Field final {
  public:
    MLE_NO_COPY_MOVE(Field)

    struct CreateInfo {
        Tree* tree = nullptr;
        Fonts* fonts = nullptr;
        LuaCore* core = nullptr;
    };
    using CI = CreateInfo;

    explicit Field(CI ci) :
        ci_(ci) {}

    /// The player writes in this one now, at the end of its text.
    void begin(Id id);
    void end();
    [[nodiscard]] Id id() const { return id_; }
    [[nodiscard]] bool isActive() const { return id_.birth != 0; }

    /// Whether the player writes in something that lies here. False when a handler has taken the element away meanwhile.
    [[nodiscard]] bool isAround(Id id) const { return isActive() && ci_.tree->has(id) && ci_.tree->has(id_) && ci_.tree->isInside(id.node, id_.node); }
    /// What comes from the keyboard and the system. NOTHING: it is for somebody else. SUBMITTED and CANCELLED have ended it.
    input::Reaction handle(const input::Event& event);
    /// The caret goes to the letter at this point of the screen, in units. selects: up to there, from where it was before
    void point(vec2f point, bool selects);
    void selectWord(vec2f point);

    /// After the layout. pixels: in one unit
    void update(f32 dt, f32 pixels);
    /// Fonts were loaded again.
    void forgetLetters() { shape_ = {}; }

    // For whoever draws it. All places are units from the upper left corner of the element.
    /// The text with what an input method has not written yet
    [[nodiscard]] const Text& text() const { return text_; }
    /// Where a line begins
    [[nodiscard]] vec2f placeOf(usize line) const;
    /// Nothing in the half second in which it cannot be seen
    [[nodiscard]] std::optional<Box> caret() const;
    [[nodiscard]] std::vector<Box> selection() const { return isComposing() ? std::vector<Box>{} : boxesOf(edit_.anchor(), edit_.caret()); }
    /// What an input method has not written yet, for a line below it
    [[nodiscard]] std::vector<Box> composition() const;

  private:
    /// Everything of the element that the places of the letters depend on
    struct Shape {
        vec2f size{0.0F};
        Sides padding{};
        At align{};
        u16 font = 0;
        bool bold = false;
        f32 font_size = 0.0F;

        bool operator==(const Shape&) const = default;
    };
    [[nodiscard]] Shape shape() const;
    [[nodiscard]] const Node& node() const { return (*ci_.tree)[id_.node]; }
    [[nodiscard]] bool isComposing() const { return !edit_.composition().empty(); }
    /// The element can be gone after every call of a handler, or be no field for the player any more. Then this ends.
    [[nodiscard]] bool isStillThere();
    /// Up, down, home and end in the lines that are seen. False: it is another key, or not for lines.
    bool moveInLines(const input::Event& event);
    /// The last place in a line that the caret can have without being in the next one
    [[nodiscard]] usize endOf(usize line) const;
    /// Tells the new text. before: the field without the last change
    void change(const input::TextEdit& before);
    /// The table has another text.
    void take(const std::string& text);
    /// Its letters are others, or the caret is somewhere else.
    void show();

    [[nodiscard]] vec2f room() const;  ///< For the letters
    [[nodiscard]] usize lineOf(usize letter) const;
    [[nodiscard]] f32 xOf(usize line, usize letter) const;
    [[nodiscard]] usize letterAt(usize position) const;  ///< The letter that begins at this byte of the text
    [[nodiscard]] usize positionAt(vec2f point) const;   ///< The other way round, for a point of the screen
    [[nodiscard]] usize positionIn(usize line, f32 x) const;
    [[nodiscard]] Box caretBox() const;
    /// The same, but never outside of the field
    [[nodiscard]] Box shownCaret() const;
    [[nodiscard]] std::vector<Box> boxesOf(usize begin, usize end) const;

  private:
    CI ci_;
    Id id_{};
    input::TextEdit edit_{};
    std::string table_;                       // The last text of the table
    std::optional<input::TextEdit> refused_;  // What the last handler has not taken. The game may only set it in its next update.

    Text text_{};
    std::vector<Letter> letters_;
    std::vector<usize> positions_;  // Of the letters in the text with the composition, and of its end
    Shape shape_{};                 // When they got their places
    std::optional<f32> column_;     // Where the caret was before several times up and down
    vec2f shift_{0.0F};             // So far the text is moved, so that the caret can be seen.
    f32 since_moved_ = 0.0F;
    bool shows_caret_ = false;
};
}  // namespace mle::ui
