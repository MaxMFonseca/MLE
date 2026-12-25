#pragma once

#include <optional>
#include <span>
#include <vector>

#include "mle/utils/Types.h"

namespace mle::ui {
/// How much closer two letters stand than their widths say: "AV", "To". It reads the feature kern in the table GPOS of an OpenType font, also
/// through the lookups that other tables extend, which most fonts have and stb_truetype does not know. A broken font gives 0, never a crash.
class Kerning final {
  public:
    Kerning() = default;
    /// font: the whole file, which has to stay as long as this. gpos: where the table begins in it.
    Kerning(std::span<const u8> font, usize gpos);

    /// The font says something about pairs.
    [[nodiscard]] bool exists() const { return !tables_.empty(); }
    /// For two glyphs side by side, in the units of the font
    [[nodiscard]] i32 between(u32 left, u32 right) const;

  private:
    // Every place in the file is looked up through these. Behind the end there are only zeros.
    [[nodiscard]] u32 u16At(usize place) const;
    [[nodiscard]] u32 u32At(usize place) const { return u16At(place) << 16U | u16At(place + 2); }

    /// The place of a glyph in a coverage table
    [[nodiscard]] std::optional<u32> coverage(usize table, u32 glyph) const;
    [[nodiscard]] u32 classOf(usize table, u32 glyph) const;
    /// Nothing when this table does not know the pair, and the next one of the same lookup has to be asked.
    [[nodiscard]] std::optional<i32> look(usize table, u32 left, u32 right) const;

  private:
    std::span<const u8> font_;
    std::vector<std::vector<usize>> tables_;  // For each lookup the places of its tables with pairs
};
}  // namespace mle::ui
