#include "Fonts.h"

#include <stb_truetype.h>

#include <algorithm>
#include <array>
#include <optional>
#include <ranges>
#include <span>
#include <unordered_map>
#include <utility>

#include "Kerning.h"
#include "mle/core/Files.h"
#include "mle/core/Logger.h"

namespace mle::ui {
namespace {
constexpr std::string_view REGULAR = "-Regular";
constexpr std::string_view BOLD = "-Bold";
constexpr u32 GPOS = 0x47504F53U;
constexpr u32 KERN = 0x6B65726EU;
constexpr u32 CMAP = 0x636D6170U;
constexpr u32 HEAD = 0x68656164U;
constexpr u32 HHEA = 0x68686561U;
constexpr u32 MAXP = 0x6D617870U;

/// The number in so many bytes at a place in a file, the highest first. Behind the end there are only zeros.
u32 numberAt(std::span<const u8> file, usize place, usize size) {
    u32 n = 0;
    for (usize i = place; i < place + size; ++i) {
        n = n << 8U | (i < file.size() ? file[i] : 0U);
    }
    return n;
}

struct Table {
    u32 name = 0;
    usize begin = 0;
    usize size = 0;
};
/// What is in the file of a font that begins there. Nothing when a part of the file is missing.
std::vector<Table> tablesOf(std::span<const u8> file, usize font) {
    std::vector<Table> tables(numberAt(file, font + 4, 2));
    for (usize i = 0; i < tables.size(); ++i) {
        const usize entry = font + 12 + i * 16;
        tables[i] = {.name = numberAt(file, entry, 4), .begin = numberAt(file, entry + 8, 4), .size = numberAt(file, entry + 12, 4)};
        if (entry + 16 > file.size() || tables[i].begin + tables[i].size > file.size()) {
            return {};
        }
    }
    return tables;
}

/// stb_truetype believes every number in a file. This says whether those that it reads at once are there and make sense.
bool isUsable(std::span<const u8> file, std::span<const Table> tables) {
    const auto begin_of = [&](u32 name, usize least) {
        const auto found = std::ranges::find(tables, name, &Table::name);
        return found != tables.end() && found->size >= least ? found->begin : 0;
    };
    const usize head = begin_of(HEAD, 54);
    const usize hhea = begin_of(HHEA, 36);
    const usize maxp = begin_of(MAXP, 6);
    const usize cmap = begin_of(CMAP, 4);
    if (head == 0 || hhea == 0 || maxp == 0 || cmap == 0 || begin_of(CMAP, 4 + usize{numberAt(file, cmap + 2, 2)} * 8) == 0) {
        return false;
    }
    const u32 units = numberAt(file, head + 18, 2);
    return units >= 16 && units <= 16'384 && numberAt(file, hhea + 34, 2) > 0;
}

/// The glyph of a letter, 0 when there is none: https://learn.microsoft.com/en-us/typography/opentype/spec/cmap
u32 glyphIn(std::span<const u8> file, usize table, u32 code) {
    const auto at = [&](usize place, usize size = 2) { return numberAt(file, table + place, size); };
    const u32 format = at(0);
    if (format == 0) {
        return code < 256 ? at(6 + code, 1) : 0;
    }
    if (format == 6) {
        const u32 first = at(6);
        return code >= first && code - first < at(8) ? at(10 + usize{code - first} * 2) : 0;
    }
    if (format == 4) {
        const u32 count = at(6) / 2;
        const usize ends = 14;
        const usize starts = ends + usize{count} * 2 + 2;
        const usize deltas = starts + usize{count} * 2;
        const usize offsets = deltas + usize{count} * 2;
        const auto numbers = std::views::iota(0U, count);
        const u32 i = *std::ranges::lower_bound(numbers, code, {}, [&](u32 k) { return at(ends + usize{k} * 2); });
        if (i == count || code < at(starts + usize{i} * 2)) {
            return 0;
        }
        const u32 delta = at(deltas + usize{i} * 2);
        const usize offset = offsets + usize{i} * 2;
        if (at(offset) == 0) {
            return (code + delta) & 0xFFFFU;
        }
        const u32 glyph = at(offset + at(offset) + usize{code - at(starts + usize{i} * 2)} * 2);
        return glyph != 0 ? (glyph + delta) & 0xFFFFU : 0;
    }
    if (format == 12 || format == 13) {
        const auto numbers = std::views::iota(0U, at(12, 4));
        const u32 i = *std::ranges::lower_bound(numbers, code, {}, [&](u32 k) { return at(16 + usize{k} * 12 + 4, 4); });
        const usize group = 16 + usize{i} * 12;
        if (i == numbers.size() || code < at(group, 4)) {
            return 0;
        }
        return at(group + 8, 4) + (format == 12 ? code - at(group, 4) : 0);
    }
    return 0;
}
}  // namespace

/// One file. Without one it has the letters for tests.
struct Fonts::Face {
    std::string name{};
    std::optional<Files::File> file{};
    Bytes data{};
    stbtt_fontinfo info{};
    Kerning kerning{};
    f32 em = 0.0F;  // One unit of the font
    f32 ascent = 1.0F;
    f32 line = 1.2F;
    std::unordered_map<char32, Letter> letters{};
    std::unordered_map<u64, f32> pairs{};

    void load();
    [[nodiscard]] u32 glyph(char32 code) const;
    [[nodiscard]] f32 width(u32 glyph) const;
    [[nodiscard]] bool isTest() const { return em == 0.0F; }
};

void Fonts::Face::load() {
    const auto found = Files::i().find(name);
    file.reset();
    data.clear();
    letters.clear();
    pairs.clear();
    em = 0.0F;
    if (found.empty()) {
        return;
    }
    file = found.front();
    if (auto data_r = Files::i().read(*file)) {
        data = std::move(*data_r);
    }
    const int start = data.size() < 16 ? 0 : std::max(0, stbtt_GetFontOffsetForIndex(data.data(), 0));
    const auto tables = tablesOf(data, as<usize>(start));
    if (!isUsable(data, tables) || stbtt_InitFont(&info, data.data(), start) == 0) {
        MLE_E("{} is no font, or a part of it is missing", file->label);
        return;
    }
    em = stbtt_ScaleForMappingEmToPixels(&info, 1.0F);
    int up = 0;
    int down = 0;
    int gap = 0;
    stbtt_GetFontVMetrics(&info, &up, &down, &gap);
    ascent = as<f32>(up) * em;
    line = as<f32>(up - down) * em;
    const auto gpos = std::ranges::find(tables, GPOS, &Table::name);
    kerning = gpos != tables.end() ? Kerning{data, gpos->begin} : Kerning{};
    // Without kerning in there, stb_truetype may only look into the old table for it, when that has all of its pairs.
    info.gpos = 0;
    const auto kern = std::ranges::find(tables, KERN, &Table::name);
    if (kern == tables.end() || kern->size < 18 || kern->size < 18 + usize{numberAt(data, kern->begin + 10, 2)} * 6) {
        info.kern = 0;
    }
}

u32 Fonts::Face::glyph(char32 code) const {
    const u32 glyph = glyphIn(data, as<usize>(info.index_map), as<u32>(code));
    return glyph < as<u32>(info.numGlyphs) ? glyph : 0;
}

f32 Fonts::Face::width(u32 glyph) const {  // All behind the last one have its width.
    const u32 count = numberAt(data, as<usize>(info.hhea) + 34, 2);
    return as<f32>(numberAt(data, as<usize>(info.hmtx) + usize{std::min(glyph, count - 1)} * 4, 2)) * em;
}

Fonts::Fonts() {
    faces_.push_back(std::make_unique<Face>());
    fonts_.resize(TEST_FONT + 1U);
    fonts_[TEST_FONT].name = TEST;
}

Fonts::~Fonts() = default;

u16 Fonts::find(std::string_view name) {
    for (usize i = TEST_FONT; i < fonts_.size(); ++i) {
        if (fonts_[i].name == name) {
            return as<u16>(i);
        }
    }
    if (!Files::i().has(name)) {
        return 0;
    }
    const u16 regular = loadFace(std::string{name});
    if (faces_[regular]->isTest()) {
        return 0;
    }
    fonts_.push_back({.name = std::string{name}, .faces = {regular, regular}});
    findBold(fonts_.back());
    return as<u16>(fonts_.size() - 1);
}

void Fonts::findBold(Font& font) {
    if (const usize place = font.name.rfind(REGULAR); place != std::string::npos) {
        const std::string bold = std::string{font.name}.replace(place, REGULAR.size(), BOLD);
        const u16 face = Files::i().has(bold) ? loadFace(bold) : font.faces[0];
        font.faces[1] = faces_[face]->isTest() ? font.faces[0] : face;
    }
}

u16 Fonts::loadFace(const std::string& file) {
    for (usize i = 1; i < faces_.size(); ++i) {
        if (faces_[i]->name == file) {
            return as<u16>(i);
        }
    }
    auto face = std::make_unique<Face>();
    face->name = file;
    face->load();
    faces_.push_back(std::move(face));
    return as<u16>(faces_.size() - 1);
}

bool Fonts::setMore(const std::vector<std::string>& names) {
    std::vector<u16> more;
    for (const auto& name : names) {
        if (const u16 font = find(name); font != 0) {
            more.push_back(font);
        }
    }
    return more != std::exchange(more_, more);
}

const Fonts::Face& Fonts::face(u16 font) const {
    return *faces_[fonts_[font].faces[0]];
}

f32 Fonts::lineHeight(u16 font) const {
    return face(font).line;
}

f32 Fonts::ascent(u16 font) const {
    return face(font).ascent;
}

Fonts::Letter Fonts::letter(u16 font, bool bold, char32 code) {
    const u16 own = fonts_[font].faces[bold ? 1 : 0];
    const auto look = [&](u16 number) -> Letter {
        Face& face = *faces_[number];
        if (face.isTest()) {
            return {.face = number, .glyph = as<u32>(code), .width = 0.5F};
        }
        const auto [entry, is_new] = face.letters.try_emplace(code);
        Letter& letter = entry->second;
        if (is_new) {
            const u32 glyph = face.glyph(code);
            letter = {.face = number, .missing = glyph == 0, .glyph = glyph, .width = face.width(glyph)};
        }
        return letter;
    };

    const Letter wanted = look(own);
    if (!wanted.missing) {
        return wanted;
    }
    for (const u16 other : more_) {
        if (const Letter found = look(fonts_[other].faces[bold ? 1 : 0]); !found.missing) {
            return found;
        }
    }
    return wanted;
}

f32 Fonts::kerning(const Letter& left, const Letter& right) {
    Face& face = *faces_[left.face];
    if (left.face != right.face || face.isTest()) {
        return 0.0F;
    }
    const auto [entry, is_new] = face.pairs.try_emplace(u64{left.glyph} << 32U | right.glyph, 0.0F);
    if (is_new) {
        entry->second = face.em * as<f32>(face.kerning.exists() ? face.kerning.between(left.glyph, right.glyph)
                                                                : stbtt_GetGlyphKernAdvance(&face.info, as<int>(left.glyph), as<int>(right.glyph)));
    }
    return entry->second;
}

bool Fonts::reload() {
    bool changed = false;
    for (usize i = 1; i < faces_.size(); ++i) {
        const auto found = Files::i().find(faces_[i]->name);
        if (!found.empty() && faces_[i]->file != found.front()) {  // One that is gone stays as it was, because somebody may still show it.
            faces_[i]->load();
            changed = true;
        }
    }
    for (Font& font : fonts_) {
        const u16 before = font.faces[1];
        findBold(font);
        changed = changed || font.faces[1] != before;
    }
    return changed;
}
}  // namespace mle::ui
