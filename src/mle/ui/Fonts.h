#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "mle/math/Types.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// How large letters are. All lengths belong to a font size of 1.
///
/// A font is a file, or two when there is one with -Bold instead of -Regular in its name. It has a number, and each of its files is a face
/// with a number of its own, because a letter that a font does not have comes from another one.
class Fonts final {
  public:
    MLE_NO_COPY_MOVE(Fonts)

    /// The font for tests of the layout: all letters are half as wide as they are high, and a line is 1.2 times as high.
    static constexpr std::string_view TEST = "test";
    static constexpr u16 TEST_FONT = 1;

    struct Letter {
        u16 face = 0;
        bool missing = false;  ///< No font has it, so it is a box.
        u32 glyph = 0;         ///< Its number in the file
        f32 width = 0.0F;
    };

    Fonts();
    ~Fonts();

    /// The number of a font, 0 when there is no such file, or when it is no font.
    u16 find(std::string_view name);
    /// The files that are asked for letters that a font does not have, in this order. Returns whether they are others than before.
    bool setMore(const std::vector<std::string>& names);

    [[nodiscard]] Letter letter(u16 font, bool bold, char32 code);
    /// How much closer the right one stands, mostly below 0
    [[nodiscard]] f32 kerning(const Letter& left, const Letter& right);
    [[nodiscard]] f32 lineHeight(u16 font) const;
    /// From the upper edge of a line to the foot of the letters
    [[nodiscard]] f32 ascent(u16 font) const;

    /// How a letter looks at every size: for each pixel of a small picture how far it is from the edge of the letter.
    struct Field {
        vec2i corner{0};  ///< Its upper left one, from the foot of the letter at its left edge
        vec2u size{0};    ///< 0 when nothing is seen of the letter
        /// Any thread, and slow. One byte for a pixel: 128 is the edge, and each pixel farther inside is UI_FIELD_STEPS more. Empty when there is no memory.
        std::function<Bytes()> make{};
    };
    static constexpr f32 FIELD_SIZE = 48.0F;  ///< The font size of these pictures, in pixels
    static constexpr i32 FIELD_ROOM = 9;      ///< So many pixels are around the letter, for outlines.
    [[nodiscard]] Field field(u16 face, u32 glyph) const;

    /// Reads all files again that have changed. Returns whether there were any.
    bool reload();

  private:
    struct Face;
    struct Font {
        std::string name;
        std::array<u16, 2> faces{};  // Regular and bold
    };

    u16 loadFace(const std::string& file);
    void findBold(Font& font);
    [[nodiscard]] const Face& face(u16 font) const;

  private:
    std::vector<Font> fonts_;                   // By their number, 0 is none
    std::vector<std::unique_ptr<Face>> faces_;  // The same
    std::vector<u16> more_;                     // Fonts
};
}  // namespace mle::ui
