#include "Field.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "Fonts.h"
#include "LuaCore.h"
#include "mle/input/Input.h"
#include "mle/math/Types2D.h"
#include "mle/utils/String.h"

namespace mle::ui {
using input::Reaction;

namespace {
constexpr f32 CARET_WIDTH = 2.0F;
constexpr f32 BLINK_SECONDS = 0.5F;  // So long it is there, and then so long it is not.
}  // namespace

void Field::begin(Id id) {
    if (id == id_) {
        return;
    }
    end();
    if (!ci_.tree->has(id)) {
        return;  // Something has happened at the end of the other one.
    }
    id_ = id;
    edit_ = input::TextEdit{{.multi_line = node().spec.place.max_lines > 1}};
    shift_ = vec2f{0.0F};
    table_ = node().spec.text;
    refused_.reset();
    edit_.setText(table_);
    show();
}

void Field::end() {
    if (!isActive()) {
        return;
    }
    const auto before = edit_;
    if (edit_.keepComposition()) {
        change(before);
    }
    if (ci_.tree->has(id_)) {
        ci_.tree->repaint(id_.node);
    }
    id_ = {};
    Input::i().stopText();
}

Reaction Field::handle(const input::Event& event) {
    using enum input::EventType;
    const bool is_for_it = event.type == PRESS || event.type == REPEAT || event.type == TEXT || event.type == COMPOSITION;
    if (!is_for_it || !isStillThere()) {
        return Reaction::NOTHING;
    }
    if (moveInLines(event)) {
        return Reaction::MOVED;
    }
    const auto before = edit_;
    const Reaction reaction = edit_.handle(event);
    switch (reaction) {
        case Reaction::NOTHING:
        case Reaction::USED:
            break;
        case Reaction::MOVED:
            refused_.reset();
            show();
            break;
        case Reaction::CHANGED:
            change(before);
            break;
        case Reaction::SUBMITTED:
        case Reaction::CANCELLED:
            end();
            break;
    }
    return reaction;
}

void Field::change(const input::TextEdit& before) {
    const Id id = id_;
    ci_.core->send(id, "on_change", edit_.text());
    std::ignore = ci_.core->call("update");
    if (id != id_ || !isStillThere()) {
        return;  // The handler has taken it away, or the player writes somewhere else now.
    }
    const std::string text = node().spec.text;
    refused_.reset();
    if (text == edit_.text()) {
        table_ = text;
        show();
    } else if (text == before.text()) {  // As if nothing had happened, also for the undo
        refused_ = std::exchange(edit_, before);
        std::ignore = edit_.handle({.type = input::EventType::COMPOSITION});
        table_ = text;
        show();
    } else {
        take(text);
    }
}

void Field::take(const std::string& text) {
    table_ = text;
    if (refused_ && refused_->text() == text) {
        edit_ = *refused_;
    } else {
        const usize caret = refused_ ? refused_->caret() : edit_.caret();
        edit_.setText(text);
        edit_.setCaret(std::min(caret, edit_.text().size()));
    }
    refused_.reset();
    show();
}

void Field::show() {
    since_moved_ = 0.0F;
    shows_caret_ = true;
    column_.reset();
    shape_ = shape();
    const usize begin = std::min(edit_.caret(), edit_.anchor());
    const usize end = std::max(edit_.caret(), edit_.anchor());
    std::string text = edit_.text();
    if (isComposing()) {
        text.replace(begin, end - begin, edit_.composition());
    }
    letters_.clear();
    positions_.clear();
    for (usize i = 0; i < text.size();) {
        positions_.push_back(i);
        letters_.push_back({.code = nextChar(text, i)});
    }
    positions_.push_back(text.size());

    std::ignore = text_.measure(letters_, *ci_.fonts, node().font, node().bold);
    text_.breakLines({.width = node().spec.place.max_lines > 1 ? room().x : Text::ANY, .font_size = node().font_size, .is_field = true});

    // The text moves only as far as it has to.
    const Box caret = caretBox();
    const vec2f start = node().spec.place.padding.start;
    vec2f all{CARET_WIDTH, as<f32>(text_.lines().size()) * text_.lineHeight() * node().font_size};
    for (const auto& line : text_.lines()) {
        all.x = std::max(all.x, line.width * node().font_size + CARET_WIDTH);
    }
    for (const int axis : {0, 1}) {
        const f32 before = start[axis] - caret.pos[axis];
        const f32 behind = caret.end()[axis] - start[axis] - room()[axis];
        shift_[axis] += before > 0.0F ? -before : std::max(0.0F, behind);
        shift_[axis] = std::clamp(shift_[axis], 0.0F, std::max(0.0F, all[axis] - room()[axis]));
    }
    ci_.tree->repaint(id_.node);
}

Field::Shape Field::shape() const {
    const Spec& spec = node().spec;
    return {
        .size = node().size, .padding = spec.place.padding, .align = spec.place.align, .font = node().font, .bold = node().bold, .font_size = node().font_size};
}

bool Field::isStillThere() {
    if (isActive() && (!ci_.tree->has(id_) || !node().spec.is_field || ci_.tree->isDisabled(id_.node))) {
        if (ci_.tree->has(id_)) {
            ci_.tree->repaint(id_.node);
        }
        id_ = {};
        Input::i().stopText();
    }
    return isActive();
}

void Field::update(f32 dt, f32 pixels) {
    if (!isStillThere()) {
        return;
    }
    if (node().spec.text != table_) {
        take(node().spec.text);
    } else if (shape() != shape_) {
        show();
    }
    since_moved_ += dt;
    if (const bool shows = std::fmod(since_moved_, 2.0F * BLINK_SECONDS) < BLINK_SECONDS; shows != std::exchange(shows_caret_, shows)) {
        ci_.tree->repaint(id_.node);
    }
    const Box caret = shownCaret();
    const Box& box = node().box;
    Input::i().startText({(box.pos + caret.pos * box.scale) * pixels, caret.size * box.scale * pixels});
}

void Field::point(vec2f point, bool selects) {
    if (isStillThere() && isComposing()) {  // The input method has lost its place.
        const auto before = edit_;
        std::ignore = edit_.keepComposition();
        Input::i().stopText();
        change(before);
    }
    if (isStillThere()) {
        refused_.reset();
        edit_.setCaret(positionAt(point), selects);
        show();
    }
}

void Field::selectWord(vec2f point) {
    if (isStillThere()) {
        refused_.reset();
        edit_.selectWord(positionAt(point));
        show();
    }
}

// Places ----------------------------------------------------------------------------------------------------------------------------------

vec2f Field::room() const {
    const Sides& padding = node().spec.place.padding;
    return glm::max(vec2f{0.0F}, node().size - padding.start - padding.end);
}

vec2f Field::placeOf(usize line) const {
    const auto align = as<u32>(node().spec.place.align);
    const f32 height = text_.lineHeight() * node().font_size;
    const vec2f all{text_.lines()[line].width * node().font_size, as<f32>(text_.lines().size()) * height};
    const vec2f left = glm::max(vec2f{0.0F}, room() - all) * vec2f{as<f32>(align % 3), as<f32>(align / 3)} * 0.5F;
    return node().spec.place.padding.start + left - shift_ + vec2f{0.0F, as<f32>(line) * height};
}

usize Field::lineOf(usize letter) const {
    const auto lines = text_.lines();
    const auto next = std::ranges::upper_bound(lines, letter, {}, [](const Text::Line& line) { return usize{line.begin}; });
    return next == lines.begin() ? 0 : as<usize>(next - lines.begin()) - 1;
}

f32 Field::xOf(usize line, usize letter) const {
    const auto& [begin, end, width, tail] = text_.lines()[line];
    const auto places = text_.places();
    if (letter <= begin || begin == end) {
        return 0.0F;
    }
    const auto& last = places[std::min<usize>(letter, end) - 1];
    return as<f32>(last.x + last.width - places[begin].x) * node().font_size;
}

usize Field::letterAt(usize position) const {
    return as<usize>(std::ranges::lower_bound(positions_, position) - positions_.begin());
}

usize Field::positionAt(vec2f point) const {
    const Box& box = node().box;
    const vec2f place = (point - box.pos) / std::max(box.scale, 0.001F);
    const f32 height = std::max(text_.lineHeight() * node().font_size, 1.0F);
    const f32 row = std::floor((place.y - placeOf(0).y) / height);
    return positionIn(as<usize>(std::clamp(row, 0.0F, as<f32>(text_.lines().size() - 1))), place.x);
}

usize Field::positionIn(usize line, f32 x) const {
    usize best = text_.lines()[line].begin;
    for (usize letter = best; letter <= text_.lines()[line].end; ++letter) {
        const auto distance = [&](usize to) { return std::abs(placeOf(line).x + xOf(line, to) - x); };
        best = distance(letter) < distance(best) ? letter : best;
    }
    return positions_[best];
}

bool Field::moveInLines(const input::Event& event) {
    using enum input::Source;
    const bool is_key = event.type == input::EventType::PRESS || event.type == input::EventType::REPEAT;
    const auto source = is_key ? input::withoutNumLock(event) : NONE;
    const bool is_vertical = source == UP || source == DOWN;
    const auto others = input::KeyModFlagBits::CTRL | input::KeyModFlagBits::ALT | input::KeyModFlagBits::SUPER;
    if (!(is_vertical || source == HOME || source == END) || event.mods.any(others) || isComposing() || node().spec.place.max_lines <= 1) {
        return false;
    }
    const usize letter = letterAt(edit_.caret());
    const usize line = lineOf(letter);
    const f32 x = column_.value_or(placeOf(line).x + xOf(line, letter));
    usize position = source == HOME ? positions_[text_.lines()[line].begin] : endOf(line);
    if (source == UP) {
        position = line == 0 ? 0 : std::min(positionIn(line - 1, x), endOf(line - 1));
    } else if (source == DOWN) {
        position = line + 1 == text_.lines().size() ? edit_.text().size() : std::min(positionIn(line + 1, x), endOf(line + 1));
    }
    edit_.setCaret(position, event.mods.have(input::KeyModFlagBits::SHIFT));
    refused_.reset();
    show();
    column_ = is_vertical ? std::optional{x} : std::nullopt;
    return true;
}

usize Field::endOf(usize line) const {
    if (line + 1 == text_.lines().size()) {
        return positions_.back();
    }
    const usize next = text_.lines()[line + 1].begin;
    const usize end = text_.lines()[line].end;
    // A line that goes on in the next one ends before the spaces between them, or inside of a word that is too long.
    return letters_[next - 1].code == '\n' ? positions_[next - 1] : end < next ? positions_[end] : input::previous(edit_.text(), positions_[next]);
}

Box Field::caretBox() const {
    const usize position = isComposing() ? std::min(edit_.caret(), edit_.anchor()) + edit_.compositionCaret() : edit_.caret();
    const usize letter = letterAt(position);
    const usize line = lineOf(letter);
    return {.pos = placeOf(line) + vec2f{xOf(line, letter), 0.0F}, .size = {CARET_WIDTH, text_.lineHeight() * node().font_size}};
}

Box Field::shownCaret() const {
    Box ret = caretBox();
    const f32 last = node().spec.place.padding.start.x + std::max(0.0F, room().x - CARET_WIDTH);
    ret.pos.x = std::min(ret.pos.x, last);  // Behind a text at the right edge there is no room for it.
    return ret;
}

std::optional<Box> Field::caret() const {
    return isActive() && shows_caret_ ? std::optional{shownCaret()} : std::nullopt;
}

std::vector<Box> Field::composition() const {
    const usize begin = std::min(edit_.caret(), edit_.anchor());
    return isComposing() ? boxesOf(begin, begin + edit_.composition().size()) : std::vector<Box>{};
}

std::vector<Box> Field::boxesOf(usize begin, usize end) const {
    std::vector<Box> boxes;
    const usize first = letterAt(std::min(begin, end));
    const usize last = letterAt(std::max(begin, end));
    for (usize line = lineOf(first); isActive() && first < last && line <= lineOf(last); ++line) {
        const f32 from = xOf(line, first);
        const f32 to = xOf(line, last);
        boxes.push_back({.pos = placeOf(line) + vec2f{from, 0.0F}, .size = {to - from, text_.lineHeight() * node().font_size}});
    }
    return boxes;
}
}  // namespace mle::ui
