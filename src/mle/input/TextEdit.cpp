#include "TextEdit.h"

#include <SDL3/SDL_clipboard.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <array>
#include <iterator>
#include <memory>

#include "mle/core/Logger.h"
#include "mle/utils/String.h"

namespace mle::input {
namespace {
struct Range {
    char32 first;
    char32 last;
};

// What belongs to the character before it. In Unicode 15 these are the marks (Mn, Mc and Me) and Extend, SpacingMark, V, T and ZWJ of the property
// Grapheme_Cluster_Break. The other characters that nobody sees are here too, so the caret never seems to stand still.
constexpr std::array<Range, 259> MARKS = {
    {{0xAD, 0xAD},       {0x300, 0x36F},     {0x483, 0x489},     {0x591, 0x5BD},     {0x5BF, 0x5BF},     {0x5C1, 0x5C2},     {0x5C4, 0x5C5},
     {0x5C7, 0x5C7},     {0x610, 0x61A},     {0x64B, 0x65F},     {0x670, 0x670},     {0x6D6, 0x6DC},     {0x6DF, 0x6E4},     {0x6E7, 0x6E8},
     {0x6EA, 0x6ED},     {0x711, 0x711},     {0x730, 0x74A},     {0x7A6, 0x7B0},     {0x7EB, 0x7F3},     {0x7FD, 0x7FD},     {0x816, 0x819},
     {0x81B, 0x823},     {0x825, 0x827},     {0x829, 0x82D},     {0x859, 0x85B},     {0x898, 0x89F},     {0x8CA, 0x8E1},     {0x8E3, 0x903},
     {0x93A, 0x93C},     {0x93E, 0x94F},     {0x951, 0x957},     {0x962, 0x963},     {0x981, 0x983},     {0x9BC, 0x9BC},     {0x9BE, 0x9CD},
     {0x9D7, 0x9D7},     {0x9E2, 0x9E3},     {0x9FE, 0xA03},     {0xA3C, 0xA51},     {0xA70, 0xA71},     {0xA75, 0xA75},     {0xA81, 0xA83},
     {0xABC, 0xABC},     {0xABE, 0xACD},     {0xAE2, 0xAE3},     {0xAFA, 0xB03},     {0xB3C, 0xB3C},     {0xB3E, 0xB57},     {0xB62, 0xB63},
     {0xB82, 0xB82},     {0xBBE, 0xBCD},     {0xBD7, 0xBD7},     {0xC00, 0xC04},     {0xC3C, 0xC3C},     {0xC3E, 0xC56},     {0xC62, 0xC63},
     {0xC81, 0xC83},     {0xCBC, 0xCBC},     {0xCBE, 0xCD6},     {0xCE2, 0xCE3},     {0xCF3, 0xD03},     {0xD3B, 0xD3C},     {0xD3E, 0xD4D},
     {0xD57, 0xD57},     {0xD62, 0xD63},     {0xD81, 0xD83},     {0xDCA, 0xDDF},     {0xDF2, 0xDF3},     {0xE31, 0xE31},     {0xE33, 0xE3A},
     {0xE47, 0xE4E},     {0xEB1, 0xEB1},     {0xEB3, 0xEBC},     {0xEC8, 0xECE},     {0xF18, 0xF19},     {0xF35, 0xF35},     {0xF37, 0xF37},
     {0xF39, 0xF39},     {0xF3E, 0xF3F},     {0xF71, 0xF84},     {0xF86, 0xF87},     {0xF8D, 0xFBC},     {0xFC6, 0xFC6},     {0x102B, 0x103E},
     {0x1056, 0x1059},   {0x105E, 0x1060},   {0x1062, 0x1064},   {0x1067, 0x106D},   {0x1071, 0x1074},   {0x1082, 0x108D},   {0x108F, 0x108F},
     {0x109A, 0x109D},   {0x1160, 0x11FF},   {0x135D, 0x135F},   {0x1712, 0x1715},   {0x1732, 0x1734},   {0x1752, 0x1753},   {0x1772, 0x1773},
     {0x17B4, 0x17D3},   {0x17DD, 0x17DD},   {0x180B, 0x180D},   {0x180F, 0x180F},   {0x1885, 0x1886},   {0x18A9, 0x18A9},   {0x1920, 0x193B},
     {0x1A17, 0x1A1B},   {0x1A55, 0x1A7F},   {0x1AB0, 0x1B04},   {0x1B34, 0x1B44},   {0x1B6B, 0x1B73},   {0x1B80, 0x1B82},   {0x1BA1, 0x1BAD},
     {0x1BE6, 0x1BF3},   {0x1C24, 0x1C37},   {0x1CD0, 0x1CD2},   {0x1CD4, 0x1CE8},   {0x1CED, 0x1CED},   {0x1CF4, 0x1CF4},   {0x1CF7, 0x1CF9},
     {0x1DC0, 0x1DFF},   {0x200B, 0x200F},   {0x202A, 0x202E},   {0x2060, 0x206F},   {0x20D0, 0x20F0},   {0x2CEF, 0x2CF1},   {0x2D7F, 0x2D7F},
     {0x2DE0, 0x2DFF},   {0x302A, 0x302F},   {0x3099, 0x309A},   {0xA66F, 0xA672},   {0xA674, 0xA67D},   {0xA69E, 0xA69F},   {0xA6F0, 0xA6F1},
     {0xA802, 0xA802},   {0xA806, 0xA806},   {0xA80B, 0xA80B},   {0xA823, 0xA827},   {0xA82C, 0xA82C},   {0xA880, 0xA881},   {0xA8B4, 0xA8C5},
     {0xA8E0, 0xA8F1},   {0xA8FF, 0xA8FF},   {0xA926, 0xA92D},   {0xA947, 0xA953},   {0xA980, 0xA983},   {0xA9B3, 0xA9C0},   {0xA9E5, 0xA9E5},
     {0xAA29, 0xAA36},   {0xAA43, 0xAA43},   {0xAA4C, 0xAA4D},   {0xAA7B, 0xAA7D},   {0xAAB0, 0xAAB0},   {0xAAB2, 0xAAB4},   {0xAAB7, 0xAAB8},
     {0xAABE, 0xAABF},   {0xAAC1, 0xAAC1},   {0xAAEB, 0xAAEF},   {0xAAF5, 0xAAF6},   {0xABE3, 0xABEA},   {0xABEC, 0xABED},   {0xD7B0, 0xD7FB},
     {0xFB1E, 0xFB1E},   {0xFE00, 0xFE0F},   {0xFE20, 0xFE2F},   {0xFF9E, 0xFF9F},   {0x101FD, 0x101FD}, {0x102E0, 0x102E0}, {0x10376, 0x1037A},
     {0x10A01, 0x10A0F}, {0x10A38, 0x10A3F}, {0x10AE5, 0x10AE6}, {0x10D24, 0x10D27}, {0x10EAB, 0x10EAC}, {0x10EFD, 0x10EFF}, {0x10F46, 0x10F50},
     {0x10F82, 0x10F85}, {0x11000, 0x11002}, {0x11038, 0x11046}, {0x11070, 0x11070}, {0x11073, 0x11074}, {0x1107F, 0x11082}, {0x110B0, 0x110BA},
     {0x110C2, 0x110C2}, {0x11100, 0x11102}, {0x11127, 0x11134}, {0x11145, 0x11146}, {0x11173, 0x11173}, {0x11180, 0x11182}, {0x111B3, 0x111C0},
     {0x111C9, 0x111CC}, {0x111CE, 0x111CF}, {0x1122C, 0x11237}, {0x1123E, 0x1123E}, {0x11241, 0x11241}, {0x112DF, 0x112EA}, {0x11300, 0x11303},
     {0x1133B, 0x1133C}, {0x1133E, 0x1134D}, {0x11357, 0x11357}, {0x11362, 0x11374}, {0x11435, 0x11446}, {0x1145E, 0x1145E}, {0x114B0, 0x114C3},
     {0x115AF, 0x115C0}, {0x115DC, 0x115DD}, {0x11630, 0x11640}, {0x116AB, 0x116B7}, {0x1171D, 0x1172B}, {0x1182C, 0x1183A}, {0x11930, 0x1193E},
     {0x11940, 0x11940}, {0x11942, 0x11943}, {0x119D1, 0x119E0}, {0x119E4, 0x119E4}, {0x11A01, 0x11A0A}, {0x11A33, 0x11A39}, {0x11A3B, 0x11A3E},
     {0x11A47, 0x11A47}, {0x11A51, 0x11A5B}, {0x11A8A, 0x11A99}, {0x11C2F, 0x11C3F}, {0x11C92, 0x11CB6}, {0x11D31, 0x11D45}, {0x11D47, 0x11D47},
     {0x11D8A, 0x11D97}, {0x11EF3, 0x11EF6}, {0x11F00, 0x11F01}, {0x11F03, 0x11F03}, {0x11F34, 0x11F42}, {0x13440, 0x13440}, {0x13447, 0x13455},
     {0x16AF0, 0x16AF4}, {0x16B30, 0x16B36}, {0x16F4F, 0x16F4F}, {0x16F51, 0x16F92}, {0x16FE4, 0x16FF1}, {0x1BC9D, 0x1BC9E}, {0x1CF00, 0x1CF46},
     {0x1D165, 0x1D169}, {0x1D16D, 0x1D172}, {0x1D17B, 0x1D182}, {0x1D185, 0x1D18B}, {0x1D1AA, 0x1D1AD}, {0x1D242, 0x1D244}, {0x1DA00, 0x1DA36},
     {0x1DA3B, 0x1DA6C}, {0x1DA75, 0x1DA75}, {0x1DA84, 0x1DA84}, {0x1DA9B, 0x1DAAF}, {0x1E000, 0x1E02A}, {0x1E08F, 0x1E08F}, {0x1E130, 0x1E136},
     {0x1E2AE, 0x1E2AE}, {0x1E2EC, 0x1E2EF}, {0x1E4EC, 0x1E4EF}, {0x1E8D0, 0x1E8D6}, {0x1E944, 0x1E94A}, {0x1F3FB, 0x1F3FF}, {0xE0020, 0xE01EF}}};

constexpr char32 JOINER = 0x200D;

bool isMark(char32 c) {
    const auto* const it = std::ranges::upper_bound(MARKS, c, {}, &Range::first);
    return it != MARKS.begin() && c <= std::prev(it)->last;
}

/// What a joiner can add to an emoji.
bool isPicture(char32 c) {
    return (c >= 0x2190 && c <= 0x2BFF) || (c >= 0x1F000 && c <= 0x1FAFF);
}

/// Two of them are the flag of a country.
bool isFlagLetter(char32 c) {
    return c >= 0x1F1E6 && c <= 0x1F1FF;
}

bool isContinuation(char c) {
    return (as<u8>(c) & 0xC0U) == 0x80U;
}

/// The character at a position in valid UTF-8, which is not the end.
char32 charAt(std::string_view text, usize position) {
    const u32 lead = as<u8>(text[position]);
    const usize more = lead < 0x80 ? 0 : (lead < 0xE0 ? 1 : (lead < 0xF0 ? 2 : 3));
    u32 c = more == 0 ? lead : lead & (0x3FU >> more);
    for (usize i = 1; i <= more; ++i) {
        c = c << 6U | (as<u8>(text[position + i]) & 0x3FU);
    }
    return as<char32>(c);
}

/// Where the character before a position starts. Not for 0.
usize charBefore(std::string_view text, usize position) {
    do {
        --position;
    } while (position > 0 && isContinuation(text[position]));
    return position;
}

/// Where the character at a position ends. Not for the end.
usize charAfter(std::string_view text, usize position) {
    do {
        ++position;
    } while (position < text.size() && isContinuation(text[position]));
    return position;
}

usize countChars(std::string_view text) {
    return as<usize>(std::ranges::count_if(text, [](char c) { return !isContinuation(c); }));
}

/// Between two characters as people see them. These are the rules of Unicode for that, without the ones for scripts that join letters.
bool isBoundary(std::string_view text, usize position) {
    if (position == 0 || position >= text.size()) {
        return true;
    }
    if (isContinuation(text[position])) {
        return false;
    }
    const char32 after = charAt(text, position);
    const usize start = charBefore(text, position);
    const char32 before = charAt(text, start);
    if (before == '\n') {
        return true;
    }
    if (isMark(after) || (before == JOINER && isPicture(after))) {
        return false;
    }
    if (!isFlagLetter(before) || !isFlagLetter(after)) {
        return true;
    }
    usize flag_letters = 1;
    for (usize i = start; i > 0 && isFlagLetter(charAt(text, charBefore(text, i))); i = charBefore(text, i)) {
        ++flag_letters;
    }
    return flag_letters % 2 == 0;
}

/// The first boundary that is not before a position.
usize boundaryFrom(std::string_view text, usize position) {
    while (!isBoundary(text, position)) {
        ++position;
    }
    return std::min(position, text.size());
}

/// The last boundary that is not after a position.
usize boundaryUpTo(std::string_view text, usize position) {
    while (!isBoundary(text, position)) {
        --position;
    }
    return position;
}

usize next(std::string_view text, usize position) {
    return boundaryFrom(text, position + 1);
}

usize previous(std::string_view text, usize position) {
    return position == 0 ? 0 : boundaryUpTo(text, position - 1);
}

/// A double click between two kinds means the last one of them.
enum class CharKind : u8 { SPACE, SIGN, WORD };

CharKind kindOf(char32 c) {
    if (c <= ' ' || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x205F || c == 0x3000) {
        return CharKind::SPACE;
    }
    if (c < 0x80) {
        const bool in_word = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
        return in_word ? CharKind::WORD : CharKind::SIGN;
    }
    const bool sign = (c <= 0xBF && c != 0xAA && c != 0xB5 && c != 0xBA) || c == 0xD7 || c == 0xF7 || (c >= 0x2010 && c <= 0x205E) ||
                      (c >= 0x3001 && c <= 0x3003) || (c >= 0x3008 && c <= 0x3011) || c == 0x60C || c == 0x61B || c == 0x61F || c == 0x6D4 ||
                      (c >= 0xFF01 && c <= 0xFF65 && kindOf(c - 0xFEE0) == CharKind::SIGN) || isPicture(c);
    return sign ? CharKind::SIGN : CharKind::WORD;
}

/// Where the characters of one kind that end at a position start. Marks belong to the character before them.
usize startOf(CharKind kind, std::string_view text, usize position) {
    while (position > 0 && kindOf(charAt(text, previous(text, position))) == kind) {
        position = previous(text, position);
    }
    return position;
}

usize endOf(CharKind kind, std::string_view text, usize position) {
    while (position < text.size() && kindOf(charAt(text, position)) == kind) {
        position = next(text, position);
    }
    return position;
}

usize wordBefore(std::string_view text, usize position) {
    position = startOf(CharKind::SPACE, text, position);
    return position == 0 ? 0 : startOf(kindOf(charAt(text, previous(text, position))), text, position);
}

usize wordAfter(std::string_view text, usize position) {
    if (position < text.size()) {
        position = endOf(kindOf(charAt(text, position)), text, position);
    }
    return endOf(CharKind::SPACE, text, position);
}

/// Keys that only change what the next one writes can have no letter: accents, the locks, and some of Japanese and Korean keyboards.
bool isForTyping(Source source) {
    const u32 code = std::to_underlying(source);
    return (code <= SDL_SCANCODE_CAPSLOCK && code != SDL_SCANCODE_TAB) || code == SDL_SCANCODE_NUMLOCKCLEAR || code == SDL_SCANCODE_NONUSBACKSLASH ||
           (code >= SDL_SCANCODE_INTERNATIONAL1 && code <= SDL_SCANCODE_LANG9);
}

/// Without Num Lock the keypad has arrows and more.
Source withoutNumLock(const Event& event) {
    constexpr std::array KEYS = {Source::END,  Source::DOWN, Source::NONE, Source::LEFT, Source::NONE, Source::RIGHT,
                                 Source::HOME, Source::UP,   Source::NONE, Source::NONE, Source::DEL};
    const u32 i = std::to_underlying(event.source) - std::to_underlying(Source::KP_1);
    return event.letter == 0 && i < KEYS.size() && KEYS.at(i) != Source::NONE ? KEYS.at(i) : event.source;
}
}  // namespace

Reaction TextEdit::handle(const Event& event) {
    switch (event.type) {
        case EventType::TEXT: {
            const bool composed = !takeComposition().empty();
            return write(event.text, Kind::TYPED) ? Reaction::CHANGED : (composed ? Reaction::MOVED : Reaction::USED);
        }
        case EventType::COMPOSITION:
            return compose(event);
        case EventType::PRESS:
        case EventType::REPEAT:
            return isKey(event.source) ? handleKey(event) : Reaction::NOTHING;
        default:
            return Reaction::NOTHING;
    }
}

Reaction TextEdit::compose(const Event& event) {
    if (event.text.empty() && composition_.empty()) {
        return Reaction::USED;
    }
    composition_ = event.text;
    const auto skip = [this](usize from, f32 chars) {
        for (u32 i = 0; as<f32>(i) < chars && from < composition_.size(); ++i) {
            from = charAfter(composition_, from);
        }
        return from;
    };
    composition_caret_ = event.value.x < 0.0F ? composition_.size() : skip(0, event.value.x);
    composition_mark_ = skip(composition_caret_, event.value.y);
    return Reaction::MOVED;
}

Reaction TextEdit::handleKey(const Event& event) {
    if (isModifier(event.source) || !composition_.empty()) {
        return Reaction::USED;  // Shift is a part of typing, and the input method does something with the others.
    }
    const bool alt = event.mods.any(KeyModFlagBits::ALT | KeyModFlagBits::SUPER);
    if (alt && !event.mods.have(KeyModFlagBits::CTRL)) {
        return Reaction::NOTHING;
    }
    const bool shift = event.mods.have(KeyModFlagBits::SHIFT);
    const bool ctrl = event.mods.have(KeyModFlagBits::CTRL) && !alt;  // Ctrl and Alt together are AltGr on Windows, which writes letters.
    const bool collapse = !shift && !ctrl && caret_ != anchor_;
    const Source source = withoutNumLock(event);
    switch (source) {
        case Source::LEFT:
            return move(collapse ? selectionStart() : (ctrl ? wordBefore(text_, caret_) : previous(text_, caret_)), shift);
        case Source::RIGHT:
            return move(collapse ? selectionEnd() : (ctrl ? wordAfter(text_, caret_) : next(text_, caret_)), shift);
        case Source::HOME:
            return move(ctrl ? 0 : lineStart(caret_), shift);
        case Source::END:
            return move(ctrl ? text_.size() : lineEnd(caret_), shift);
        case Source::UP:
        case Source::DOWN:
            return ci_.multi_line ? moveLine(source == Source::DOWN, shift) : Reaction::NOTHING;
        case Source::BACKSPACE:
            return ctrl ? erase(wordBefore(text_, caret_), Kind::OTHER) : erase(previous(text_, caret_), Kind::ERASED_BACKWARD);
        case Source::DEL:
            return ctrl ? erase(wordAfter(text_, caret_), Kind::OTHER) : erase(next(text_, caret_), Kind::ERASED_FORWARD);
        case Source::ENTER:
        case Source::KP_ENTER:
            if (ci_.multi_line && !ctrl) {
                return insert("\n") ? Reaction::CHANGED : Reaction::USED;
            }
            return event.type == EventType::PRESS ? Reaction::SUBMITTED : Reaction::USED;
        case Source::ESCAPE:
            return event.type == EventType::PRESS ? Reaction::CANCELLED : Reaction::USED;
        default:
            break;
    }
    if (ctrl) {
        return handleShortcut(event.letter, shift);
    }
    return event.letter != 0 || isForTyping(source) ? Reaction::USED : Reaction::NOTHING;
}

Reaction TextEdit::handleShortcut(char32 letter, bool shift) {
    switch (letter) {
        case 'a':
            setCaret(0);
            return move(text_.size(), true);
        case 'c':
            copy();
            return Reaction::USED;
        case 'x':
            copy();
            return erase(caret_, Kind::OTHER);
        case 'v':
            return paste();
        case 'z':
            return shift ? redo() : undo();
        case 'y':
            return redo();
        default:
            return Reaction::NOTHING;
    }
}

void TextEdit::setText(std::string_view text) {
    const std::string copy{text};  // It may be a part of this one.
    text_.clear();
    caret_ = 0;
    anchor_ = 0;
    takeComposition();
    write(copy, Kind::OTHER);
    steps_.clear();
    done_ = 0;
    merging_ = false;
}

std::string_view TextEdit::selectedText() const {
    return std::string_view{text_}.substr(selectionStart(), selectionEnd() - selectionStart());
}

void TextEdit::setCaret(usize position, bool select) {
    caret_ = boundaryFrom(text_, position);
    anchor_ = select ? anchor_ : caret_;
    column_.reset();
    merging_ = false;
}

void TextEdit::selectWord(usize position) {
    position = boundaryFrom(text_, position);
    const auto before = position > 0 ? kindOf(charAt(text_, previous(text_, position))) : CharKind::SPACE;
    const auto after = position < text_.size() ? kindOf(charAt(text_, position)) : CharKind::SPACE;
    const auto kind = std::max(before, after);
    setCaret(startOf(kind, text_, position));
    setCaret(endOf(kind, text_, position), true);
}

usize TextEdit::lineStart(usize position) const {
    const usize line_break = position == 0 ? std::string::npos : text_.rfind('\n', position - 1);
    return line_break == std::string::npos ? 0 : line_break + 1;
}

usize TextEdit::lineEnd(usize position) const {
    return std::min(text_.find('\n', position), text_.size());
}

Reaction TextEdit::move(usize to, bool select) {
    const usize caret = caret_;
    const usize anchor = anchor_;
    setCaret(to, select);
    return caret == caret_ && anchor == anchor_ ? Reaction::USED : Reaction::MOVED;
}

Reaction TextEdit::moveLine(bool down, bool select) {
    const usize start = lineStart(caret_);
    const usize end = lineEnd(caret_);
    usize column = column_.value_or(0);
    for (usize i = start; !column_ && i < caret_; i = next(text_, i)) {
        ++column;
    }

    usize to = down ? text_.size() : 0;  // From the last line to the end of the text, and from the first one to its start.
    if (down ? end < text_.size() : start > 0) {
        to = down ? end + 1 : lineStart(start - 1);
        const usize to_end = lineEnd(to);
        for (usize i = 0; i < column && to < to_end; ++i) {
            to = next(text_, to);
        }
    }
    const Reaction reaction = move(to, select);
    column_ = column;
    return reaction;
}

Reaction TextEdit::erase(usize to, Kind kind) {
    const bool selected = caret_ != anchor_;
    const usize begin = selected ? selectionStart() : std::min(caret_, to);
    const usize end = selected ? selectionEnd() : std::max(caret_, to);
    if (begin == end) {
        return Reaction::USED;
    }
    replace(begin, end, "", selected ? Kind::OTHER : kind);
    return Reaction::CHANGED;
}

std::u32string TextEdit::filter(std::string_view text) const {
    std::u32string ret;
    char32 before = 0;
    for (char32 c : toUtf32(text)) {
        const bool windows_line_break = before == '\r' && c == '\n';
        before = c;
        if (windows_line_break) {
            continue;
        }
        if (c == '\r' || c == 0x85 || c == 0x2028 || c == 0x2029) {
            c = '\n';
        }
        if (c == '\t' || (c == '\n' && !ci_.multi_line)) {
            c = ' ';
        }
        const bool line_break = c == '\n';
        const bool control = c < ' ' || (c >= 0x7F && c < 0xA0) || c == 0xFEFF;  // The last one is the mark at the start of a file.
        if (line_break || (!control && (!ci_.accepts || ci_.accepts(c)))) {
            ret += c;
        }
    }
    return ret;
}

bool TextEdit::write(std::string_view text, Kind kind) {
    std::string added = toUtf8(filter(text));
    const usize kept = countChars(text_) - countChars(selectedText());
    if (const usize room = ci_.max_chars - std::min(kept, ci_.max_chars); countChars(added) > room) {
        usize end = 0;
        for (usize i = 0; i < room; ++i) {
            end = charAfter(added, end);
        }
        added.resize(boundaryUpTo(added, end));
    }
    if (added.empty()) {
        return false;
    }
    replace(selectionStart(), selectionEnd(), added, kind);
    return true;
}

void TextEdit::replace(usize begin, usize end, std::string_view text, Kind kind) {
    Step step{.kind = kind, .position = begin, .removed = text_.substr(begin, end - begin), .inserted = std::string{text}, .caret = caret_, .anchor = anchor_};
    text_.replace(begin, end - begin, text);
    caret_ = boundaryFrom(text_, begin + text.size());
    anchor_ = caret_;
    column_.reset();

    steps_.resize(done_);
    if (!merge(step)) {
        steps_.push_back(std::move(step));
    }
    done_ = steps_.size();
    merging_ = true;
}

bool TextEdit::merge(const Step& step) {
    if (!merging_ || steps_.empty() || steps_.back().kind != step.kind) {
        return false;
    }
    Step& last = steps_.back();
    switch (step.kind) {
        case Kind::TYPED: {
            const bool is_word = next(step.inserted, 0) < step.inserted.size();  // From an input method, for languages without spaces.
            const bool new_word = is_word || (isSpace(last.inserted.back()) && !isSpace(step.inserted.front()));
            if (!step.removed.empty() || step.position != last.position + last.inserted.size() || new_word) {
                return false;
            }
            last.inserted += step.inserted;
            return true;
        }
        case Kind::ERASED_BACKWARD:
            if (step.position + step.removed.size() != last.position) {
                return false;
            }
            last.removed.insert(0, step.removed);
            last.position = step.position;
            return true;
        case Kind::ERASED_FORWARD:
            if (step.position != last.position) {
                return false;
            }
            last.removed += step.removed;
            return true;
        case Kind::OTHER:
            return false;
    }
    MLE_UNREACHABLE;
}

Reaction TextEdit::undo() {
    if (done_ == 0) {
        return Reaction::USED;
    }
    const Step& step = steps_[--done_];
    text_.replace(step.position, step.inserted.size(), step.removed);
    setCaret(step.anchor);
    setCaret(step.caret, true);
    return Reaction::CHANGED;
}

Reaction TextEdit::redo() {
    if (done_ == steps_.size()) {
        return Reaction::USED;
    }
    const Step& step = steps_[done_++];
    text_.replace(step.position, step.removed.size(), step.inserted);
    setCaret(step.position + step.inserted.size());
    return Reaction::CHANGED;
}

void TextEdit::copy() const {
    if (caret_ != anchor_ && !SDL_SetClipboardText(std::string{selectedText()}.c_str())) {
        MLE_W("The text is not in the clipboard: {}", SDL_GetError());
    }
}

Reaction TextEdit::paste() {
    const std::unique_ptr<char, decltype(&SDL_free)> text{SDL_GetClipboardText(), &SDL_free};
    return text && insert(text.get()) ? Reaction::CHANGED : Reaction::USED;
}
}  // namespace mle::input
