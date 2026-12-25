#include "Kerning.h"

#include <bit>
#include <set>

#include "mle/utils/Utils.h"

namespace mle::ui {
namespace {
constexpr u32 PAIRS = 2;      // The type of a lookup
constexpr u32 EXTENSION = 9;  // It only says where the real one is, because that is too far away for 16 bits.
constexpr u32 X_ADVANCE = 4;  // A bit of the format of a value
constexpr u32 KERN = 0x6B65726EU;
constexpr u32 MOST_TABLES = 1'000;   // Fonts have some dozens. A broken one would take forever.
constexpr u32 MOST_STEPS = 100'000;  // The same table can be named again and again.
}  // namespace

// The names of the tables and what is in them: https://learn.microsoft.com/en-us/typography/opentype/spec/gpos

Kerning::Kerning(std::span<const u8> font, usize gpos) :
    font_(font) {
    const usize features = gpos + u16At(gpos + 6);
    const usize lookups = gpos + u16At(gpos + 8);
    std::set<u32> used;
    u32 steps = 0;
    for (u32 i = 0; i < u16At(features); ++i) {
        const usize record = features + 2 + usize{i} * 6;
        if (u32At(record) != KERN) {
            continue;
        }
        const usize feature = features + u16At(record + 4);
        for (u32 k = 0; k < u16At(feature + 2) && used.size() < MOST_TABLES && steps < MOST_STEPS; ++k, ++steps) {
            used.insert(u16At(feature + 4 + usize{k} * 2));
        }
    }
    u32 count = 0;
    for (const u32 i : used) {
        if (i >= u16At(lookups)) {
            continue;
        }
        const usize lookup = lookups + u16At(lookups + 2 + usize{i} * 2);
        std::vector<usize> tables;
        for (u32 k = 0; k < u16At(lookup + 4) && count < MOST_TABLES; ++k, ++count) {
            u32 type = u16At(lookup);
            usize table = lookup + u16At(lookup + 6 + usize{k} * 2);
            if (type == EXTENSION) {
                type = u16At(table + 2);
                table += u32At(table + 4);
            }
            if (type == PAIRS) {
                tables.push_back(table);
            }
        }
        if (!tables.empty()) {
            tables_.push_back(std::move(tables));
        }
    }
}

i32 Kerning::between(u32 left, u32 right) const {
    i32 sum = 0;
    for (const auto& lookup : tables_) {
        for (const usize table : lookup) {
            if (const auto found = look(table, left, right)) {
                sum += *found;
                break;
            }
        }
    }
    return sum;
}

std::optional<i32> Kerning::look(usize table, u32 left, u32 right) const {
    const auto place = coverage(table + u16At(table + 2), left);
    if (!place) {
        return std::nullopt;
    }
    const u32 format = u16At(table + 4);
    const usize first_size = as<usize>(std::popcount(format)) * 2;
    const usize both_sizes = first_size + as<usize>(std::popcount(u16At(table + 6))) * 2;
    const auto advance = [&](usize value) {
        return (format & X_ADVANCE) != 0 ? i32{as<i16>(u16At(value + as<usize>(std::popcount(format & (X_ADVANCE - 1))) * 2))} : 0;
    };

    if (u16At(table) == 1) {  // For each glyph on the left a sorted list of those on the right
        if (*place >= u16At(table + 8)) {
            return std::nullopt;
        }
        const usize pairs = table + u16At(table + 10 + usize{*place} * 2);
        u32 begin = 0;
        u32 end = u16At(pairs);
        while (begin < end) {
            const u32 middle = (begin + end) / 2;
            const usize pair = pairs + 2 + usize{middle} * (2 + both_sizes);
            const u32 glyph = u16At(pair);
            if (glyph == right) {
                return advance(pair + 2);
            }
            (glyph < right ? begin : end) = glyph < right ? middle + 1 : middle;
        }
        return std::nullopt;
    }
    if (u16At(table) != 2) {
        return std::nullopt;
    }
    // A value for each pair of classes
    const u32 left_class = classOf(table + u16At(table + 8), left);
    const u32 right_class = classOf(table + u16At(table + 10), right);
    const u32 right_count = u16At(table + 14);
    if (left_class >= u16At(table + 12) || right_class >= right_count) {
        return std::nullopt;
    }
    return advance(table + 16 + (usize{left_class} * right_count + right_class) * both_sizes);
}

std::optional<u32> Kerning::coverage(usize table, u32 glyph) const {
    const u32 count = u16At(table + 2);
    const bool ranges = u16At(table) == 2;
    const usize size = ranges ? 6 : 2;
    u32 begin = 0;
    u32 end = count;
    while (begin < end) {
        const u32 middle = (begin + end) / 2;
        const usize entry = table + 4 + usize{middle} * size;
        const u32 first = u16At(entry);
        const u32 last = ranges ? u16At(entry + 2) : first;
        if (glyph < first) {
            end = middle;
        } else if (glyph > last) {
            begin = middle + 1;
        } else {
            return ranges ? u16At(entry + 4) + glyph - first : middle;
        }
    }
    return std::nullopt;
}

u32 Kerning::classOf(usize table, u32 glyph) const {
    if (u16At(table) == 1) {
        const u32 first = u16At(table + 2);
        return glyph >= first && glyph - first < u16At(table + 4) ? u16At(table + 6 + usize{glyph - first} * 2) : 0;
    }
    u32 begin = 0;
    u32 end = u16At(table + 2);
    while (begin < end) {
        const u32 middle = (begin + end) / 2;
        const usize range = table + 4 + usize{middle} * 6;
        if (glyph < u16At(range)) {
            end = middle;
        } else if (glyph > u16At(range + 2)) {
            begin = middle + 1;
        } else {
            return u16At(range + 4);
        }
    }
    return 0;
}

u32 Kerning::u16At(usize place) const {
    return place + 2 <= font_.size() ? u32{font_[place]} << 8U | font_[place + 1] : 0;
}
}  // namespace mle::ui
