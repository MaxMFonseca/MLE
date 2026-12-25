#include "Text.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <utility>

#include "Fonts.h"
#include "mle/utils/String.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
namespace {
constexpr char32 SOFT_HYPHEN = 0xAD;
constexpr f32 IMAGE_WIDTH = 1.1F;  // With a bit of room behind it
constexpr f32 KEY_ROOM = 0.3F;     // At each side of its name
constexpr f32 TOLERANCE = 0.01F;   // In units, so that a text fits into the room that was made for it
constexpr u32 SHRINK_STEP = 5;     // Percent

/// Reads the marks of one text.
class MarkReader final {
  public:
    MLE_NO_COPY_MOVE(MarkReader)

    MarkReader(const Marks& marks, std::vector<Letter>& letters) :
        marks_(marks),
        letters_(letters) {}

    std::string read(std::string_view text) {
        for (usize i = 0; i < text.size();) {
            if (text[i] != '<') {
                add(nextChar(text, i));
                continue;
            }
            if (text.substr(i).starts_with("<<")) {
                add('<');
                i += 2;
                continue;
            }
            const usize end = text.find_first_of("<>\n", i + 1);
            const bool is_whole = end != std::string_view::npos && text[end] == '>';
            const auto mark = is_whole ? text.substr(i, end + 1 - i) : text.substr(i, 1);
            if (is_whole && use(mark.substr(1, mark.size() - 2))) {
                i = end + 1;
                continue;
            }
            if (problem_.empty()) {
                problem_ =
                    is_whole ? fmt::format("\"{}\" is no mark: a colour, b, a file, key: or /", mark) : "\"<\" begins a mark, for the sign itself write \"<<\"";
            }
            add('<');
            ++i;
        }
        return std::move(problem_);
    }

  private:
    struct Style {
        std::optional<u32> color{};
        bool bold = false;
    };

    void add(char32 code, bool joined = false) { add({.joined = joined, .code = code}); }
    void add(Letter letter) {
        letter.bold = styles_.back().bold;
        letter.color = styles_.back().color;
        letters_.push_back(letter);
    }

    bool use(std::string_view mark) {
        constexpr std::string_view KEY = "key:";
        Style style = styles_.back();
        if (mark == "/") {
            if (styles_.size() > 1) {
                styles_.pop_back();
            }
            return true;
        }
        if (mark.starts_with(KEY)) {
            const auto name_r = marks_.key(mark.substr(KEY.size()));
            if (!name_r) {
                problem_ = problem_.empty() ? name_r.error() : problem_;
                return false;
            }
            add({.kind = Letter::Kind::KEY_BEGIN});
            for (usize i = 0; i < name_r->size();) {
                add(nextChar(*name_r, i), true);
            }
            add({.kind = Letter::Kind::KEY_END, .joined = true});
            return true;
        }
        if (mark.contains('.')) {
            const auto image = marks_.image(mark);
            if (!image) {
                problem_ = problem_.empty() ? image.error() : problem_;
                return false;
            }
            add({.kind = Letter::Kind::IMAGE, .image = *image});
            return true;
        }
        if (mark == "b") {
            style.bold = true;
        } else if (const auto color = marks_.color(mark)) {
            style.color = color;
        } else {
            return false;
        }
        styles_.push_back(style);
        return true;
    }

  private:
    const Marks& marks_;
    std::vector<Letter>& letters_;
    std::vector<Style> styles_{Style{}};  // One more for every mark that </> ends
    std::string problem_;
};

bool isLetter(const Letter& letter, char32 code) {
    return letter.kind == Letter::Kind::LETTER && letter.code == code;
}
}  // namespace

std::string readMarks(std::string_view text, const Marks& marks, std::vector<Letter>& letters) {
    letters.clear();
    return MarkReader{marks, letters}.read(text);
}

void readPlain(std::string_view text, std::vector<Letter>& letters) {
    letters.clear();
    for (usize i = 0; i < text.size();) {
        letters.push_back({.code = nextChar(text, i)});
    }
}

std::u32string Text::measure(std::span<const Letter> letters, Fonts& fonts, u16 font, bool bold) {
    std::u32string missing;
    line_height_ = fonts.lineHeight(font);
    ascent_ = fonts.ascent(font);
    hyphen_ = fonts.letter(font, bold, HYPHEN).width;
    dots_ = fonts.letter(font, bold, DOTS).width;
    places_.clear();
    lines_.clear();
    shrink_ = 1.0F;
    room_.reset();

    f64 x = 0.0;
    std::optional<Fonts::Letter> last;  // The one on the left, if there is no gap
    for (const Letter& letter : letters) {
        Place place{.x = x, .code = letter.code, .joined = letter.joined};
        if (letter.kind != Letter::Kind::LETTER) {
            place.width = letter.kind == Letter::Kind::IMAGE ? IMAGE_WIDTH : KEY_ROOM;
            last.reset();
        } else if (letter.code == '\n') {
            last.reset();
        } else if (letter.code != SOFT_HYPHEN) {
            const auto found = fonts.letter(font, bold || letter.bold, letter.code);
            place.x += last ? fonts.kerning(*last, found) : 0.0F;
            place.width = found.width;
            place.glyph = found.glyph;
            place.face = found.face;
            place.missing = found.missing;
            if (found.missing && !missing.contains(letter.code)) {
                missing += letter.code;
            }
            last = found;
        }
        x = isLetter(letter, '\n') ? 0.0 : place.x + place.width;
        places_.push_back(place);
    }
    findStops(letters);
    return missing;
}

void Text::findStops(std::span<const Letter> letters) {
    const auto size = as<u32>(letters.size());
    // Something that is no space, so that a hyphen beside it is in the middle of a word
    const auto is_word = [&](u32 i) { return i < size && !isLetter(letters[i], ' ') && !isLetter(letters[i], '\n'); };
    stops_.clear();
    u32 spaces = 0;  // Where those begin that are in front of i
    for (u32 i = 0; i < size; ++i) {
        const Letter& letter = letters[i];
        if (letter.joined || letter.kind != Letter::Kind::LETTER) {
            spaces = i + 1;
            continue;
        }
        if (letter.code == ' ') {
            if (is_word(i + 1)) {
                stops_.push_back({.end = spaces, .next = i + 1, .all = spaces});
                spaces = i + 1;
            }
            continue;
        }
        if (letter.code == '\n') {
            stops_.push_back({.end = spaces, .next = i + 1, .all = i, .must = true});
        } else if (letter.code == SOFT_HYPHEN && i > 0 && is_word(i - 1)) {
            stops_.push_back({.end = i, .next = i + 1, .all = i, .tail = hyphen_});
        } else if (letter.code == HYPHEN && i > 0 && is_word(i - 1) && is_word(i + 1) && !isLetter(letters[i + 1], HYPHEN)) {
            stops_.push_back({.end = i + 1, .next = i + 1, .all = i + 1});
        }
        spaces = i + 1;
    }
    stops_.push_back({.end = spaces, .next = size, .all = size, .must = true});

    longest_line_ = 0.0F;
    longest_piece_ = 0.0F;
    u32 line = 0;
    u32 piece = 0;
    for (const Stop& stop : stops_) {
        longest_piece_ = std::max(longest_piece_, widthOf(piece, stop.end) + stop.tail);
        piece = stop.next;
        if (stop.must) {
            longest_line_ = std::max(longest_line_, widthOf(line, stop.all));
            line = stop.next;
        }
    }
}

f32 Text::widthOf(u32 begin, u32 end) const {
    return end > begin ? as<f32>(places_[end - 1].x - places_[begin].x) + places_[end - 1].width : 0.0F;
}

void Text::breakLines(const Room& room) {
    if (room_ == room) {
        return;
    }
    room_ = room;
    for (u32 percent = 100;; percent -= SHRINK_STEP) {
        shrink_ = as<f32>(percent) / 100.0F;
        const f32 size = room.font_size * shrink_;
        usize most = room.max_lines > 0 ? room.max_lines : places_.size() + 1;
        if (const f32 fitting = (room.height + TOLERANCE) / (size * line_height_); fitting < as<f32>(most)) {
            most = std::max<usize>(1, as<usize>(std::max(0.0F, fitting)));
        }
        const bool is_last = room.is_field || shrink_ <= SMALLEST;
        if (tryBreaking((room.width + TOLERANCE) / size, most, is_last, room.is_field)) {
            return;
        }
    }
}

bool Text::tryBreaking(f32 width, usize most, bool anywhere, bool is_field) {
    lines_.clear();
    u32 begin = 0;
    usize first = 0;            // Stop in this line
    std::optional<usize> last;  // That fits into this line
    for (usize i = 0; i < stops_.size();) {
        const Stop& stop = stops_[i];
        if (widthOf(begin, stop.end) + stop.tail <= width) {
            if (!stop.must) {
                last = i++;
                continue;
            }
            const f32 all = widthOf(begin, stop.all);
            lines_.push_back(all <= width ? Line{.begin = begin, .end = stop.all, .width = all}
                                          : Line{.begin = begin, .end = stop.end, .width = widthOf(begin, stop.end)});
            begin = stop.next;
            ++i;
        } else if (stop.tail > 0.0F && widthOf(begin, stop.end) <= width) {  // Only its hyphen does not fit, the next stop may.
            ++i;
            continue;
        } else if (last) {
            const Stop& end = stops_[*last];
            lines_.push_back({.begin = begin, .end = end.end, .width = widthOf(begin, end.end) + end.tail, .tail = end.tail > 0.0F ? HYPHEN : 0});
            begin = end.next;
            i = *last + 1;
        } else if (!anywhere) {
            return false;
        } else {
            const Stop& end = stops_[first];
            lines_.push_back(partOf(begin, end.end, width, is_field));
            begin = lines_.back().end;
            i = first;
            if (begin == end.end) {  // It was only one letter.
                begin = end.next;
                ++i;
            }
        }
        first = i;
        last.reset();
        if (lines_.size() > most) {
            if (anywhere) {
                cut(width, most);
            }
            return anywhere;
        }
    }
    return true;
}

Text::Line Text::partOf(u32 begin, u32 end, f32 width, bool is_field) const {
    Line plain{.begin = begin, .end = end, .width = widthOf(begin, end)};
    std::optional<Line> hyphenated;
    for (u32 i = begin + 1; i < end; ++i) {
        if (places_[i].joined) {
            continue;
        }
        const f32 part = widthOf(begin, i);
        if (part <= width || plain.end == end) {
            plain = {.begin = begin, .end = i, .width = part};
        }
        if (part > width) {
            break;
        }
        if (part + hyphen_ <= width && !is_field) {
            hyphenated = {.begin = begin, .end = i, .width = part + hyphen_, .tail = HYPHEN};
        }
    }
    return hyphenated.value_or(plain);
}

void Text::cut(f32 width, usize most) {
    lines_.resize(most);
    Line& line = lines_.back();
    line.end = line.begin;
    while (line.end < places_.size() && places_[line.end].code != '\n' && widthOf(line.begin, line.end + 1) + dots_ <= width) {
        ++line.end;
    }
    while (line.end > line.begin && line.end < places_.size() && places_[line.end].joined) {
        --line.end;
    }
    while (line.end > line.begin && places_[line.end - 1].code == ' ') {
        --line.end;
    }
    line.width = widthOf(line.begin, line.end) + dots_;
    line.tail = DOTS;
}
}  // namespace mle::ui
