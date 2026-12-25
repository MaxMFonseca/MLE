#pragma once

#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
class Fonts;

/// A part of a text that is painted as a whole
struct Letter {
    enum class Kind : u8 {
        LETTER,
        IMAGE,      ///< A square as large as the letters
        KEY_BEGIN,  ///< The frame around the name of a key begins, with a bit of room.
        KEY_END,    ///< The same behind it
    };
    Kind kind = Kind::LETTER;
    bool bold = false;
    bool joined = false;         ///< No line ends in front of it, because it is in the frame of a key.
    char32 code = 0;             ///< Of a letter, 0 for everything else
    u32 image = 0;               ///< Its number in Images
    std::optional<u32> color{};  ///< Nothing: the one of the element

    bool operator==(const Letter&) const = default;
};

/// What the marks in a text mean
struct Marks {
    std::function<std::optional<u32>(std::string_view name)> color;
    std::function<std::expected<std::string, std::string>(std::string_view action)> key;  ///< What the player has to press for it, or what is wrong
    std::function<std::expected<u32, std::string>(std::string_view file)> image;          ///< Its number, or what is wrong
};
/// Reads a text like "<red400>12</> gold <icons/gold.png>". Returns what is wrong with the first mark that cannot be used, or nothing. Such a
/// mark is shown as it is.
[[nodiscard]] std::string readMarks(std::string_view text, const Marks& marks, std::vector<Letter>& letters);
/// Reads a text in which no mark counts, like that of a text field.
void readPlain(std::string_view text, std::vector<Letter>& letters);

/// Letters with their widths, broken into lines. All lengths belong to a font size of 1, only a room has units.
class Text final {
  public:
    static constexpr f32 ANY = std::numeric_limits<f32>::infinity();
    static constexpr char32 HYPHEN = '-';
    static constexpr char32 DOTS = 0x2026;
    static constexpr f32 SMALLEST = 0.75F;  ///< So much smaller its letters can get to fit.

    /// Where a letter is, and which one of a font
    struct Place {
        f64 x = 0.0;  ///< Its left edge, as if everything up to the next line break was one line
        f32 width = 0.0F;
        u32 glyph = 0;
        char32 code = 0;
        u16 face = 0;
        bool missing = false;  ///< No font has it, so it is a box.
        bool joined = false;
    };
    struct Line {
        u32 begin = 0;  ///< In places()
        u32 end = 0;
        f32 width = 0.0F;
        char32 tail = 0;  ///< HYPHEN or DOTS behind the last letter, or 0. The width has it already.
    };
    struct Room {
        f32 width = ANY;
        f32 height = ANY;
        f32 font_size = 20.0F;
        u32 max_lines = 0;      ///< 0: as many as it needs
        bool is_field = false;  ///< For what a player types: the letters keep their size, and no hyphen is added.

        bool operator==(const Room&) const = default;
    };

    /// bold: all of it is. Returns the letters that no font has.
    std::u32string measure(std::span<const Letter> letters, Fonts& fonts, u16 font, bool bold);
    void breakLines(const Room& room);

    [[nodiscard]] f32 longestLine() const { return longest_line_; }    ///< In one piece
    [[nodiscard]] f32 longestPiece() const { return longest_piece_; }  ///< The least width without breaking a word
    [[nodiscard]] f32 lineHeight() const { return line_height_; }
    [[nodiscard]] f32 ascent() const { return ascent_; }  ///< From the upper edge of a line to the foot of the letters

    [[nodiscard]] std::span<const Place> places() const { return places_; }
    [[nodiscard]] std::span<const Line> lines() const { return lines_; }
    [[nodiscard]] f32 shrink() const { return shrink_; }  ///< 1, or less when its letters got smaller
    [[nodiscard]] f32 height() const { return as<f32>(lines_.size()) * line_height_ * shrink_; }
    [[nodiscard]] bool isCut() const { return !lines_.empty() && lines_.back().tail == DOTS; }  ///< Not all of it is there.

  private:
    /// Where a line can end, or has to
    struct Stop {
        u32 end = 0;      // Behind the last letter that is painted when the line ends here
        u32 next = 0;     // Where the next line begins
        u32 all = 0;      // The same as `end`, but with the spaces at the end of a paragraph
        f32 tail = 0.0F;  // The width of a hyphen that is only seen when the line ends here
        bool must = false;
    };

    void findStops(std::span<const Letter> letters);
    /// Of the letters from `begin` up to `end`, which is not one of them
    [[nodiscard]] f32 widthOf(u32 begin, u32 end) const;
    /// Returns false when a piece is too long, or when there are too many lines. anywhere: then it breaks the piece and leaves out the lines.
    bool tryBreaking(f32 width, usize most, bool anywhere, bool is_field);
    /// The part of a piece that fits into a line, at least one letter
    [[nodiscard]] Line partOf(u32 begin, u32 end, f32 width, bool is_field) const;
    void cut(f32 width, usize most);

  private:
    std::vector<Place> places_;
    std::vector<Stop> stops_;
    std::vector<Line> lines_;
    f32 longest_line_ = 0.0F;
    f32 longest_piece_ = 0.0F;
    f32 line_height_ = 0.0F;
    f32 ascent_ = 0.0F;
    f32 hyphen_ = 0.0F;  // Widths
    f32 dots_ = 0.0F;
    f32 shrink_ = 1.0F;
    std::optional<Room> room_{};  // That the lines are made for
};
}  // namespace mle::ui
