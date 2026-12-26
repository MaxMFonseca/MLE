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
#include "mle/shaders/ui.h"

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

constexpr u32 MOST_POINTS = 10'000;                 // Of one letter
constexpr usize POINT_BYTES = 6;                    // At most
constexpr u32 LARGEST_FIELD = 512;                  // About ten letters side by side
constexpr usize AFTER = MOST_POINTS * POINT_BYTES;  // Zeros behind a file, so that its last letters pass the check too

/// Whether somebody who trusts the numbers in an outline stays in the file, and comes to an end. A letter can be made of others, which are up to
/// `depth` levels deep. points: of all of them so far. https://learn.microsoft.com/en-us/typography/opentype/spec/glyf
bool isOutlineUsable(std::span<const u8> file, const stbtt_fontinfo& info, u32 glyph, u32& points, u32 depth = 6) {
    const usize size = info.indexToLocFormat == 0 ? 2 : 4;
    const usize place = as<usize>(info.loca) + usize{glyph} * size;
    if (glyph >= as<u32>(info.numGlyphs)) {
        return true;  // Nothing is read.
    }
    const usize begin = as<usize>(info.glyf) + usize{numberAt(file, place, size)} * (size == 2 ? 2 : 1);
    if (depth == 0 || place + size * 2 > file.size() || begin + 12 > file.size()) {
        return false;
    }
    const auto contours = as<i16>(as<u16>(numberAt(file, begin, 2)));
    usize at = begin + 10;
    if (contours >= 0) {
        at += as<usize>(contours) * 2;
        const u32 own = contours > 0 ? numberAt(file, at - 2, 2) + 1 : 0;
        points += own;
        return points <= MOST_POINTS && at + 2 + numberAt(file, at, 2) + own * POINT_BYTES <= file.size();
    }
    u32 flags = 0x20;  // Another part comes.
    while ((flags & 0x20U) != 0) {
        flags = numberAt(file, at, 2);
        const bool has_offset = (flags & 0x2U) != 0;  // stb_truetype does not know the other way to place it.
        ++points;
        if (!has_offset || points > MOST_POINTS || at + 16 > file.size() || !isOutlineUsable(file, info, numberAt(file, at + 2, 2), points, depth - 1)) {
            return false;
        }
        at += (flags & 0x1U) != 0 ? 8 : 6;
        at += (flags & 0x8U) != 0 ? 2 : (flags & 0x40U) != 0 ? 4 : (flags & 0x80U) != 0 ? 8 : 0;
    }
    return true;
}
}  // namespace

/// One file. Without one it has the letters for tests.
struct Fonts::Face {
    std::string name{};
    std::optional<Files::File> file{};
    std::shared_ptr<const Bytes> data = std::make_shared<const Bytes>();  // Jobs that make letters have it too.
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
    letters.clear();
    pairs.clear();
    em = 0.0F;
    if (found.empty()) {
        return;
    }
    file = found.front();
    auto bytes = Files::i().read(*file).value_or(Bytes{});
    bytes.resize(bytes.size() + AFTER);
    data = std::make_shared<const Bytes>(std::move(bytes));
    const int start = std::max(0, stbtt_GetFontOffsetForIndex(data->data(), 0));
    const auto tables = tablesOf(std::span{*data}.first(data->size() - AFTER), as<usize>(start));
    if (!isUsable(*data, tables) || stbtt_InitFont(&info, data->data(), start) == 0) {
        MLE_E("{} is no font, or a part of it is missing", file->label);
        return;
    }
    if (info.cff.size > 0) {
        MLE_E("{} has curves of a kind that the UI cannot draw. Most fonts can also be had as .ttf.", file->label);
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
    kerning = gpos != tables.end() ? Kerning{*data, gpos->begin} : Kerning{};
    // Without kerning in there, stb_truetype may only look into the old table for it, when that has all of its pairs.
    info.gpos = 0;
    const auto kern = std::ranges::find(tables, KERN, &Table::name);
    if (kern == tables.end() || kern->size < 18 || kern->size < 18 + usize{numberAt(*data, kern->begin + 10, 2)} * 6) {
        info.kern = 0;
    }
}

u32 Fonts::Face::glyph(char32 code) const {
    const u32 glyph = glyphIn(*data, as<usize>(info.index_map), as<u32>(code));
    return glyph < as<u32>(info.numGlyphs) ? glyph : 0;
}

f32 Fonts::Face::width(u32 glyph) const {  // All behind the last one have its width.
    const u32 count = numberAt(*data, as<usize>(info.hhea) + 34, 2);
    return as<f32>(numberAt(*data, as<usize>(info.hmtx) + usize{std::min(glyph, count - 1)} * 4, 2)) * em;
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

Fonts::Field Fonts::field(u16 face, u32 glyph) const {
    constexpr i32 EDGE = 128;
    const Face& from = *faces_[face];
    vec2i begin{0};
    vec2i end{0};
    if (u32 points = 0; !from.isTest() && isOutlineUsable(*from.data, from.info, glyph, points)) {
        const f32 scale = from.em * FIELD_SIZE;
        stbtt_GetGlyphBitmapBox(&from.info, as<int>(glyph), scale, scale, &begin.x, &begin.y, &end.x, &end.y);
    } else if (from.isTest() && glyph != ' ' && glyph != 0) {
        begin = {as<i32>(FIELD_SIZE) / 16, -as<i32>(FIELD_SIZE) * 3 / 4};
        end = {as<i32>(FIELD_SIZE) * 7 / 16, 0};
    }
    const vec2u size{end - begin + FIELD_ROOM * 2};
    if (begin.x >= end.x || begin.y >= end.y || std::max(size.x, size.y) > LARGEST_FIELD) {
        return {};
    }
    Field ret{.corner = begin - FIELD_ROOM, .size = size};
    if (from.isTest()) {
        ret.make = [size] {
            Bytes pixels;
            for (u32 i = 0; i < size.x * size.y; ++i) {
                const vec2f half = vec2f{size} * 0.5F;
                const vec2f out = glm::abs(vec2f(i % size.x, i / size.x) + 0.5F - half) - half + as<f32>(FIELD_ROOM);
                const f32 inside = -glm::length(glm::max(out, vec2f{0.0F})) - std::min(std::max(out.x, out.y), 0.0F);
                pixels.push_back(as<u8>(std::clamp(EDGE + (inside * UI_FIELD_STEPS), 0.0F, 255.0F)));
            }
            return pixels;
        };
    } else {
        ret.make = [size, glyph, info = from.info, em = from.em, data = from.data] {
            vec2i made{0};
            vec2i corner{0};
            u8* const field =
                stbtt_GetGlyphSDF(&info, em * FIELD_SIZE, as<int>(glyph), FIELD_ROOM, EDGE, UI_FIELD_STEPS, &made.x, &made.y, &corner.x, &corner.y);
            Bytes pixels;
            if (field != nullptr && vec2u{made} == size) {
                pixels.assign(field, field + (usize{size.x} * size.y));
            }
            stbtt_FreeSDF(field, nullptr);
            return pixels;
        };
    }
    return ret;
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
