#include "Layout.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <optional>

#include "Fonts.h"
#include "Images.h"
#include "mle/utils/String.h"

namespace mle::ui {
namespace {
using Kind = Size::Kind;

constexpr int X = 0;
constexpr int Y = 1;
constexpr f32 UNKNOWN = -1.0F;
constexpr f32 TOLERANCE = 0.01F;  // So that a row does not break because of a rounded number
constexpr f32 FIELD_WIDTH = 12.0F;
constexpr f32 FONT_SIZE = 20.0F;

f32 paddingOf(const Node& node, int axis) {
    return node.spec.place.padding.start[axis] + node.spec.place.padding.end[axis];
}

f32 innerSize(const Node& node, int axis) {
    return std::max(0.0F, node.size[axis] - paddingOf(node, axis));
}

f32 limit(const Node& node, int axis, f32 size) {
    return std::max({0.0F, node.spec.place.min[axis], std::min(node.spec.place.max[axis], size)});
}

/// The children lie behind each other in this direction.
bool goesAlong(const Place& place, int axis) {
    return place.columns == 0 && (place.dir == Dir::ROW) == (axis == X);
}

/// Of the room in a row or column. Two halves and the gap between them are the whole.
f32 shareOf(f32 share, f32 room, f32 gap) {
    return std::max(0.0F, share * (room + gap) - gap);
}

/// How far to the right or down one of the nine words is
f32 factor(At word, int axis) {
    const auto place = as<u32>(word);
    return as<f32>(axis == X ? place % 3 : place / 3) * 0.5F;
}

/// Where something lies in its parent when so much room is left over. Below 0 it sticks out.
f32 offset(const Node& parent, int axis, f32 left) {
    return (parent.scrolls(axis) ? std::max(0.0F, left) : left) * factor(parent.spec.place.align, axis);
}

f32 cellWidth(const Place& grid, f32 room) {
    const auto columns = as<f32>(grid.columns);
    return (room - grid.gap * (columns - 1.0F)) / columns;
}

/// Its width is decided together with its height.
bool isRest(const Node& node, int axis) {
    const Kind kind = node.spec.place.size[as<usize>(axis)].kind;
    return kind == Kind::REST || (kind == Kind::FIT && axis == X && node.waits_for_ratio);
}
}  // namespace

bool Layout::isOnScreen(const Node& node) {
    const Place& place = node.spec.place;
    return node.parent == NONE || place.at == At::WORLD || place.at == At::CURSOR || (place.modal && place.at <= At::FILL);
}

void Layout::forFlow(u32 first, u32 end, auto&& fn) const {
    for (u32 n = first; n != end && n != NONE; n = (*tree_)[n].next) {
        if (Node& child = (*tree_)[n]; child.isInFlow()) {
            fn(n, child);
        }
    }
}

void Layout::setFont(u16 font) {
    if (font != std::exchange(font_, font)) {
        tree_->touch(Tree::ROOT);
    }
}

void Layout::forgetTexts() {
    for (u32 n = 0; n < tree_->size(); ++n) {
        (*tree_)[n].is_new_text = true;
    }
    tree_->touch(Tree::ROOT);
}

void Layout::run(vec2f screen) {
    if (screen != std::exchange(screen_, screen)) {
        tree_->touch(Tree::ROOT);
    }
    for (const u32 n : tree_->dirty()) {
        if ((*tree_)[n].is_dirty && !isInDirty(n)) {
            layOutAlone(n);
        }
    }
    tree_->forgetDirty();

    std::ranges::sort(areas_);
    const auto twice = std::ranges::unique(areas_);
    areas_.erase(twice.begin(), twice.end());
    for (const u32 n : areas_) {
        measureArea((*tree_)[n]);
    }
    areas_.clear();
}

bool Layout::isInDirty(u32 n) const {
    for (n = (*tree_)[n].parent; n != NONE; n = (*tree_)[n].parent) {
        if ((*tree_)[n].is_dirty) {
            return true;
        }
    }
    return false;
}

void Layout::layOutAlone(u32 n) {
    Node& node = (*tree_)[n];
    const usize begin = later_.size();
    const Room room = roomOf(node);
    prepare(n, node.isInFlow() ? UNKNOWN : room.size.y, true);
    const usize end = later_.size();

    findWish(n, X);
    node.size.x = sizeIn(node, X, room.size.x);
    spread(n, X);
    findWish(n, Y);
    node.size.y = sizeIn(node, Y, room.size.y);
    if (node.waits_for_ratio) {
        useRatio(n);
    } else {
        spread(n, Y);
    }
    if (!node.isInFlow()) {
        putInto(node, room);
    }
    for (usize i = begin; i < end; ++i) {  // Now everything around these has its size.
        layOutAlone(later_[i]);
    }
    later_.resize(begin);
    if (node.parent != NONE && (*tree_)[node.parent].spec.place.scroll != Scroll::NONE) {
        areas_.push_back(node.parent);
    }
}

At Layout::atOf(const Node& node) const {
    const At at = node.spec.place.at;
    return at == At::CELL && (*tree_)[node.parent].spec.place.columns == 0 ? At::TOP_LEFT : at;
}

Layout::Room Layout::roomOf(const Node& node) {
    if (isOnScreen(node)) {
        return {.size = screen_};
    }
    const Node& parent = (*tree_)[node.parent];
    if (atOf(node) != At::CELL) {
        return {.size = parent.size};
    }
    const Place& grid = parent.spec.place;
    const auto [column, row, columns, rows] = node.spec.place.cell;
    const f32 width = cellWidth(grid, innerSize(parent, X)) + grid.gap;
    const usize begin = line_heights_.size();
    const f32 all = pushLineHeights(parent);
    f32 above = 0.0F;
    f32 height = -grid.gap;
    for (usize i = begin; i < line_heights_.size(); ++i) {
        const usize line = i - begin + 1;
        above += line < row ? line_heights_[i] + grid.gap : 0.0F;
        height += line >= row && line < usize{row} + rows ? line_heights_[i] + grid.gap : 0.0F;
    }
    line_heights_.resize(begin);
    return {
        .pos = {grid.padding.start.x + as<f32>(column - 1) * width, grid.padding.start.y + offset(parent, Y, innerSize(parent, Y) - all) + above},
        .size = {as<f32>(columns) * width - grid.gap, std::max(0.0F, height)},
    };
}

void Layout::putInto(Node& node, const Room& room) const {
    const vec2f left = room.size - node.size;
    const At at = atOf(node);
    switch (at) {
        case At::ABOVE:
            node.pos = {0.0F, -node.size.y};
            return;
        case At::BELOW:
            node.pos = {0.0F, room.size.y};
            return;
        case At::LEFT_OF:
            node.pos = {-node.size.x, 0.0F};
            return;
        case At::RIGHT_OF:
            node.pos = {room.size.x, 0.0F};
            return;
        case At::CURSOR:
        case At::WORLD:
            node.pos = vec2f{0.0F};
            return;
        case At::FILL:
            node.pos = left * 0.5F;
            return;
        case At::POINT:
            for (const int axis : {X, Y}) {
                const Size& point = node.spec.place.point[as<usize>(axis)];
                node.pos[axis] = (point.kind == Kind::SHARE ? point.value * room.size[axis] : point.value) - node.size[axis] * 0.5F;
            }
            return;
        case At::CELL: {
            const Node& grid = (*tree_)[node.parent];
            node.pos = room.pos + vec2f{offset(grid, X, left.x), offset(grid, Y, left.y)};
            return;
        }
        default:
            node.pos = {left.x * factor(at, X), left.y * factor(at, Y)};
    }
}

// Step 1 ----------------------------------------------------------------------------------------------------------------------------------

void Layout::prepare(u32 n, f32 outside, bool is_first) {
    Node& node = (*tree_)[n];
    const Place& place = node.spec.place;
    if (is_first) {
        node.is_dirty = false;
        inherit(n);
        findProblems(n);
        if (place.scroll != Scroll::NONE) {
            areas_.push_back(n);
        } else if (!node.is_at_beginning) {  // It was an area before.
            node.is_at_beginning = true;
            node.zoom = 1.0F;
            node.content_begin = node.content_end = node.scrolled = vec2f{0.0F};
        }
    }
    const Kind width = place.size[X].kind;
    const Kind height = place.size[Y].kind;
    node.ratio = ratioOf(node);
    node.known_height = knownHeight(node, outside);
    // The rest of an area that scrolls is at least as high as its text.
    const bool is_open = node.scrolls(Y) || (node.isInFlow() && height == Kind::REST && (*tree_)[node.parent].scrolls(Y));
    node.text_height = is_open ? UNKNOWN : node.known_height;
    node.waits_for_ratio =
        node.ratio > 0.0F && height != Kind::FIT && (width == Kind::FIT ? node.known_height < 0.0F : width != Kind::UNITS || height != Kind::UNITS);

    // In lines it is their height that counts, and an open rest can get higher.
    const bool is_unknown = node.known_height < 0.0F || place.columns > 0 || place.wrap || (is_open && !node.scrolls(Y));
    const f32 inside = is_unknown ? UNKNOWN : std::max(0.0F, node.known_height - paddingOf(node, Y));
    for (u32 child = node.first; child != NONE; child = (*tree_)[child].next) {
        if ((*tree_)[child].isInFlow()) {
            prepare(child, inside, is_first);
        } else if (is_first) {
            later_.push_back(child);
        }
    }
}

void Layout::inherit(u32 n) {
    Node& node = (*tree_)[n];
    const Place& place = node.spec.place;
    const Node* const parent = node.parent != NONE ? &(*tree_)[node.parent] : nullptr;
    const f32 font_size = parent != nullptr ? parent->font_size : FONT_SIZE;
    node.font_size = place.font_size > 0.0F ? place.font_size : font_size;

    const u16 inherited = parent != nullptr ? parent->font : font_;
    const u16 font = place.font != 0 ? place.font : inherited;
    const bool bold = place.bold || (parent != nullptr && parent->bold);
    if (!node.is_new_text && font == node.font && bold == node.bold) {
        return;
    }
    node.is_new_text = false;
    node.font = font;
    node.bold = bold;
    for (const char32 letter : node.text.measure(node.spec.letters, *fonts_, font, bold)) {
        problems_.push_back({.node = n,
                             .key = "text",
                             .text = fmt::format("no font has the letter \"{}\" (U+{:04X})", toUtf8(std::u32string_view{&letter, 1}), as<u32>(letter))});
    }
}

void Layout::findProblems(u32 n) {
    const Node& node = (*tree_)[n];
    if (node.spec.place.at == At::CELL && atOf(node) != At::CELL) {
        problems_.push_back({.node = n, .key = "cell", .text = R"("cell" needs a parent with "columns")"});
    }
    if (!node.spec.letters.empty() && hasFlow(node)) {
        problems_.push_back({.node = n,
                             .key = "text",
                             .text = R"("text" cannot be together with children in the flow, they lie on each other. Put the text into a child of its own)"});
    }
}

bool Layout::hasFlow(const Node& node) const {
    u32 child = node.first;
    while (child != NONE && !(*tree_)[child].isInFlow()) {
        child = (*tree_)[child].next;
    }
    return child != NONE;
}

/// Nothing else says how large it is.
bool Layout::isImage(const Node& node) const {
    return node.spec.image != 0 && node.spec.letters.empty() && !node.spec.is_field && node.spec.slice == Sides{} && !hasFlow(node);
}

vec2f Layout::imageSize(const Node& node) const {
    return node.spec.crop.z > 0.0F ? vec2f{node.spec.crop.z, node.spec.crop.w} : images_->size(node.spec.image);
}

f32 Layout::ratioOf(const Node& node) const {
    const Place& place = node.spec.place;
    if (place.aspect > 0.0F) {
        return place.aspect;
    }
    const At at = atOf(node);
    const bool is_open = (place.size[X].kind == Kind::FIT || place.size[Y].kind == Kind::FIT) && at != At::FILL && at != At::CELL;
    if (!is_open || !isImage(node)) {
        return 0.0F;
    }
    const vec2f size = imageSize(node);
    return size.x / std::max(1.0F, size.y);
}

f32 Layout::knownHeight(const Node& node, f32 outside) const {
    const Place& place = node.spec.place;
    const Place* const parent = node.isInFlow() ? &(*tree_)[node.parent].spec.place : nullptr;
    const Size& height = place.size[Y];
    const At at = atOf(node);
    const bool is_like_room = parent == nullptr && (at == At::FILL || (at == At::CELL && place.aspect == 0.0F));
    f32 known = UNKNOWN;
    if (height.kind == Kind::UNITS) {
        known = height.value;
    } else if (outside >= 0.0F && height.kind == Kind::SHARE) {
        known = parent != nullptr && goesAlong(*parent, Y) ? shareOf(height.value, outside, parent->gap) : height.value * outside;
    } else if (outside >= 0.0F && height.kind == Kind::REST) {
        known = parent == nullptr || (parent->dir == Dir::ROW && !parent->wrap) ? outside : UNKNOWN;
    } else if (outside >= 0.0F && height.kind == Kind::FIT && is_like_room) {
        known = outside;
    } else if (height.kind == Kind::FIT && node.ratio > 0.0F && place.size[X].kind == Kind::UNITS) {
        known = limit(node, X, place.size[X].value) / node.ratio;
    } else {
        return UNKNOWN;
    }
    return known == UNKNOWN && height.kind == Kind::REST ? UNKNOWN : limit(node, Y, known);
}

// Steps 2 and 4 ---------------------------------------------------------------------------------------------------------------------------

void Layout::findWish(u32 n, int axis) {
    Node& node = (*tree_)[n];
    const Place& place = node.spec.place;
    const Size& size = place.size[as<usize>(axis)];
    const Wish children = place.columns > 0 || (place.wrap && axis == Y) ? wishOfLines(n, axis) : wishOfChildren(n, axis);
    const Wish content = wishOfContent(node, axis);
    const f32 padding = paddingOf(node, axis);
    Wish wish{
        .natural = std::max(children.natural, content.natural) + padding,
        .smallest = std::max(children.smallest, content.smallest) + padding,
        .tight = std::max(children.tight, content.tight) + padding,
    };
    if (size.kind == Kind::FIT && node.ratio > 0.0F && (axis == Y || node.known_height >= 0.0F)) {
        const f32 length = axis == Y ? node.size.x / node.ratio : node.known_height * node.ratio;
        wish = {.natural = length, .smallest = length, .tight = length};
    }
    if (node.scrolls(axis)) {
        wish.smallest = padding;
        wish.tight = padding;
    }
    if (size.kind == Kind::UNITS) {
        wish = {.natural = size.value, .smallest = size.value, .tight = size.value};
    }
    wish.natural = limit(node, axis, wish.natural);
    wish.smallest = std::min(wish.natural, limit(node, axis, wish.smallest));
    wish.tight = std::min(wish.smallest, limit(node, axis, wish.tight));
    node.wish[as<usize>(axis)] = wish;
}

Layout::Wish Layout::wishOfChildren(u32 n, int axis) {
    const Node& node = (*tree_)[n];
    const Place& place = node.spec.place;
    const bool is_sum = goesAlong(place, axis);
    const bool is_least_sum = is_sum && !place.wrap;
    f64 gap = 0.0;  // None in front of the first one
    f64 natural = 0.0;
    f64 smallest = 0.0;
    f64 tight = 0.0;
    forFlow(node.first, NONE, [&](u32 child_n, const Node& child) {
        findWish(child_n, axis);
        const Wish& wish = child.wish[as<usize>(axis)];
        natural = is_sum ? natural + gap + wish.natural : std::max(natural, f64{wish.natural});
        smallest = is_least_sum ? smallest + gap + wish.smallest : std::max(smallest, f64{wish.smallest});
        tight = is_least_sum ? tight + gap + wish.tight : std::max(tight, f64{wish.tight});
        gap = place.gap;
    });
    return {.natural = as<f32>(natural), .smallest = as<f32>(smallest), .tight = as<f32>(tight)};
}

Layout::Wish Layout::wishOfLines(u32 n, int axis) {
    const Node& node = (*tree_)[n];
    const Place& place = node.spec.place;
    const auto columns = as<f32>(place.columns);
    u32 count = 0;
    Wish widest;
    forFlow(node.first, NONE, [&](u32 child_n, Node& child) {
        findWish(child_n, axis);
        const Wish& wish = child.wish[as<usize>(axis)];
        widest.natural = std::max(widest.natural, wish.natural);
        widest.smallest = std::max(widest.smallest, wish.smallest);
        widest.tight = std::max(widest.tight, wish.tight);
        if (place.columns > 0) {
            child.line = count++ / place.columns;
        }
    });
    if (axis == X) {
        const f32 gaps = place.gap * (columns - 1.0F);
        return {.natural = widest.natural * columns + gaps, .smallest = widest.smallest * columns + gaps, .tight = widest.tight * columns + gaps};
    }
    const usize begin = line_heights_.size();
    const f32 height = pushLineHeights(node);
    line_heights_.resize(begin);
    return {.natural = height, .smallest = height, .tight = height};
}

Layout::Wish Layout::wishOfContent(Node& node, int axis) const {
    const Spec& spec = node.spec;
    Wish wish;
    if (spec.is_field) {
        f32 length = FIELD_WIDTH * node.font_size;
        if (axis == Y) {
            const usize most = std::max<usize>(1, spec.place.max_lines);
            node.text.breakLines({.width = most > 1 ? innerSize(node, X) : Text::ANY, .font_size = node.font_size, .is_field = true});
            length = as<f32>(std::clamp<usize>(node.text.lines().size(), 1, most)) * node.text.lineHeight() * node.font_size;
        }
        wish = {.natural = length, .smallest = length, .tight = length};
    } else if (!spec.letters.empty() && axis == X) {
        const f32 piece = spec.place.max_lines == 1 ? 0.0F : node.text.longestPiece() * node.font_size;  // A single line can be cut.
        wish = {.natural = node.text.longestLine() * node.font_size, .smallest = piece, .tight = piece * Text::SMALLEST};
    } else if (!spec.letters.empty()) {
        node.text.breakLines({
            .width = innerSize(node, X),
            .height = node.text_height < 0.0F ? Text::ANY : std::max(0.0F, node.text_height - paddingOf(node, Y)),
            .font_size = node.font_size,
            .max_lines = spec.place.max_lines,
        });
        const f32 height = node.text.height() * node.font_size;
        wish = {.natural = height, .smallest = height, .tight = height};
    } else if (isImage(node)) {
        const f32 length = imageSize(node)[axis];
        wish = {.natural = length, .smallest = length, .tight = length};
    }
    for (usize i = 0; i < spec.line_points; ++i) {
        const f32 length = spec.line[i][axis];
        wish = {.natural = std::max(wish.natural, length), .smallest = std::max(wish.smallest, length), .tight = std::max(wish.tight, length)};
    }
    return wish;
}

// Steps 3 and 5 ---------------------------------------------------------------------------------------------------------------------------

void Layout::spread(u32 n, int axis) {
    const Node& node = (*tree_)[n];
    const Place& place = node.spec.place;
    const f32 room = innerSize(node, axis);
    if (goesAlong(place, axis)) {
        if (place.wrap) {
            breakRow(node, room);
        } else {
            share(node, node.first, NONE, 0, axis, room);
        }
        placeAlong(node, axis, room);
    } else if (axis == Y && (place.columns > 0 || place.wrap)) {
        placeInLines(node, room);
    } else {
        placeAcross(node, axis, room);
    }
    forFlow(node.first, NONE, [&](u32 child_n, const Node& child) {
        if (axis == Y && child.waits_for_ratio) {
            useRatio(child_n);
        } else {
            spread(child_n, axis);
        }
    });
}

/// Puts as many children into every line as fit.
void Layout::breakRow(const Node& row, f32 room) {
    const Place& place = row.spec.place;
    u32 line = 0;
    u32 begin = NONE;
    f64 x = 0.0;
    forFlow(row.first, NONE, [&](u32 n, const Node& child) {
        const Size& width = child.spec.place.size[X];
        const f32 length = width.kind == Kind::SHARE ? limit(child, X, shareOf(width.value, room, place.gap)) : child.wish[X].natural;
        if (begin != NONE && x + place.gap + length > room + TOLERANCE) {
            share(row, begin, n, line++, X, room);
            begin = NONE;
        }
        x = begin == NONE ? length : x + place.gap + length;
        begin = begin == NONE ? n : begin;
    });
    share(row, begin, NONE, line, X, room);
}

void Layout::share(const Node& parent, u32 first, u32 end, u32 line, int axis, f32 room) {
    const f32 gap = parent.spec.place.gap;
    f64 left = f64{room} + gap;
    f64 needed = 0.0;  // By those that take the rest
    forFlow(first, end, [&](u32 /*n*/, Node& child) {
        const Size& size = child.spec.place.size[as<usize>(axis)];
        child.line = line;
        left -= gap;
        if (isRest(child, axis)) {
            child.size[axis] = UNKNOWN;
            needed += child.spec.place.min[axis];
            return;
        }
        child.size[axis] = size.kind == Kind::SHARE ? limit(child, axis, shareOf(size.value, room, gap)) : child.wish[as<usize>(axis)].natural;
        left -= child.size[axis];
    });
    if (needed > left && !parent.scrolls(axis)) {
        giveWay(first, end, axis, needed - left);  // Everybody who takes the rest gets his minimum then.
    }
    shareRest(first, end, axis, std::max(0.0, left), parent.scrolls(axis));
}

/// Makes children with the size of their content smaller.
void Layout::giveWay(u32 first, u32 end, int axis, f64 missing) {
    const auto a = as<usize>(axis);
    const auto for_fitting = [&](auto&& fn) {
        forFlow(first, end, [&](u32 /*n*/, Node& child) {
            if (child.spec.place.size[a].kind == Kind::FIT && child.size[axis] >= 0.0F) {
                fn(child, f64{child.wish[a].natural} - child.wish[a].smallest, f64{child.wish[a].smallest} - child.wish[a].tight);
            }
        });
    };
    f64 words = 0.0;    // What texts give when they break between their words
    f64 letters = 0.0;  // What they give after that, with smaller letters
    for_fitting([&](const Node& /*child*/, f64 first_step, f64 second_step) {
        words += first_step;
        letters += second_step;
    });
    const f64 part = words > 0.0 ? std::min(1.0, missing / words) : 0.0;
    const f64 part_of_letters = letters > 0.0 ? std::clamp((missing - words) / letters, 0.0, 1.0) : 0.0;
    for_fitting([&](Node& child, f64 first_step, f64 second_step) {
        child.size[axis] = as<f32>(child.size[axis] - first_step * part - second_step * part_of_letters);
    });
}

/// Divides what is left among the children that have no size yet.
void Layout::shareRest(u32 first, u32 end, int axis, f64 left, bool scrolls) {
    const auto is_open = [&](const Node& child) { return child.size[axis] < 0.0F; };
    u32 count = 0;
    forFlow(first, end, [&](u32 /*n*/, const Node& child) { count += is_open(child) ? 1 : 0; });
    while (count > 0) {  // Who has reached a limit is done, and the others share again.
        const f32 each = as<f32>(std::max(0.0, left) / count);
        const auto size_of = [&](const Node& child) { return std::max(limit(child, axis, each), scrolls ? child.wish[as<usize>(axis)].natural : 0.0F); };
        f64 too_much = 0.0;
        forFlow(first, end, [&](u32 /*n*/, const Node& child) { too_much += is_open(child) ? f64{size_of(child)} - each : 0.0; });
        forFlow(first, end, [&](u32 /*n*/, Node& child) {
            const f32 size = size_of(child);
            const bool is_done = too_much == 0.0 || (too_much > 0.0 ? size > each : size < each);
            if (is_done && is_open(child)) {
                child.size[axis] = size;
                left -= size;
                --count;
            }
        });
    }
}

f32 Layout::sizeIn(const Node& node, int axis, f32 room) const {
    const Place& place = node.spec.place;
    const Size& size = place.size[as<usize>(axis)];
    const Wish& wish = node.wish[as<usize>(axis)];
    const At at = atOf(node);
    if (size.kind == Kind::UNITS) {
        return wish.natural;
    }
    if (size.kind == Kind::SHARE) {
        return limit(node, axis, size.value * room);
    }
    if (isRest(node, axis) || at == At::FILL || (at == At::CELL && place.aspect == 0.0F)) {
        return limit(node, axis, room);
    }
    const f32 most = node.isInFlow() ? room : screen_[axis];  // It may be larger than its parent.
    if (wish.natural <= most) {
        return wish.natural;
    }
    const bool is_text = axis == X && !node.spec.letters.empty() && !node.spec.is_field;
    return std::max(is_text ? 0.0F : wish.tight, limit(node, axis, most));
}

f32 Layout::sizeAcross(const Node& parent, const Node& child, int axis, f32 room) const {
    const Kind kind = child.spec.place.size[as<usize>(axis)].kind;
    const bool keeps_size = parent.scrolls(axis) && (kind == Kind::FIT || kind == Kind::REST);
    return std::max(sizeIn(child, axis, room), keeps_size ? child.wish[as<usize>(axis)].natural : 0.0F);
}

void Layout::placeAlong(const Node& parent, int axis, f32 room) {
    const Place& place = parent.spec.place;
    for (u32 begin = parent.first; begin != NONE;) {  // One line of a wrapped row after the other
        f64 left = f64{room} + place.gap;
        u32 line = NONE;
        u32 end = begin;
        for (; end != NONE; end = (*tree_)[end].next) {
            const Node& child = (*tree_)[end];
            if (!child.isInFlow()) {
                continue;
            }
            if (line != NONE && line != child.line) {
                break;
            }
            line = child.line;
            left -= f64{child.size[axis]} + place.gap;
        }
        f64 at = f64{place.padding.start[axis]} + offset(parent, axis, as<f32>(left));
        forFlow(begin, end, [&](u32 /*n*/, Node& child) {
            child.pos[axis] = as<f32>(at);
            at += f64{child.size[axis]} + place.gap;
        });
        begin = end;
    }
}

void Layout::placeAcross(const Node& parent, int axis, f32 room) {
    const Place& place = parent.spec.place;
    const f32 width = place.columns > 0 ? cellWidth(place, room) : room;
    u32 count = 0;
    forFlow(parent.first, NONE, [&](u32 /*n*/, Node& child) {
        const u32 column = place.columns > 0 ? count++ % place.columns : 0;
        child.size[axis] = sizeAcross(parent, child, axis, width);
        child.pos[axis] = place.padding.start[axis] + as<f32>(column) * (width + place.gap) + offset(parent, axis, width - child.size[axis]);
    });
}

/// The heights in a grid or a wrapped row
void Layout::placeInLines(const Node& parent, f32 room) {
    const Place& place = parent.spec.place;
    const usize begin = line_heights_.size();
    const f32 all = pushLineHeights(parent);
    f64 y = f64{place.padding.start.y} + offset(parent, Y, room - all);
    u32 line = 0;
    forFlow(parent.first, NONE, [&](u32 /*n*/, Node& child) {
        for (; line < child.line; ++line) {
            y += f64{line_heights_[begin + line]} + place.gap;
        }
        const f32 height = line_heights_[begin + line];
        child.size.y = sizeAcross(parent, child, Y, height);
        child.pos.y = as<f32>(y) + offset(parent, Y, height - child.size.y);
    });
    line_heights_.resize(begin);
}

f32 Layout::pushLineHeights(const Node& parent) {
    const usize begin = line_heights_.size();
    forFlow(parent.first, NONE, [&](u32 /*n*/, const Node& child) {
        line_heights_.resize(std::max<usize>(line_heights_.size(), begin + child.line + 1));
        f32& height = line_heights_[begin + child.line];
        height = std::max(height, child.wish[Y].natural);
    });
    f64 all = 0.0;
    for (usize i = begin; i < line_heights_.size(); ++i) {
        all += f64{line_heights_[i]} + (i > begin ? parent.spec.place.gap : 0.0F);
    }
    return as<f32>(all);
}

/// It has its room, now it gets the largest size with its ratio in there. What is inside is laid out again, nothing around it moves.
void Layout::useRatio(u32 n) {
    Node& node = (*tree_)[n];
    const vec2f room = node.size;
    node.size.x = std::min(room.x, room.y * node.ratio);
    node.size.y = node.size.x / node.ratio;
    node.known_height = node.size.y;
    node.text_height = node.scrolls(Y) ? UNKNOWN : node.size.y;
    if (node.isInFlow() && node.parent != NONE) {
        const At align = (*tree_)[node.parent].spec.place.align;
        node.pos += (room - node.size) * vec2f{factor(align, X), factor(align, Y)};
    }
    const f32 inside = node.spec.place.columns > 0 || node.spec.place.wrap ? UNKNOWN : innerSize(node, Y);
    forFlow(node.first, NONE, [&](u32 child_n, const Node& /*child*/) { prepare(child_n, inside, false); });
    const auto wish = node.wish;  // The lines of a grid are as high as this says.
    for (const int axis : {X, Y}) {
        findWish(n, axis);
        spread(n, axis);
    }
    node.wish = wish;
}

void Layout::measureArea(Node& area) const {
    const Place& place = area.spec.place;
    const bool is_free = place.scroll == Scroll::FREE;
    area.content_begin = vec2f{0.0F};
    area.content_end = vec2f{0.0F};
    std::optional<vec2f> middle;  // Of the child that an area begins with that moves in all directions
    for (u32 n = area.first; n != NONE; n = (*tree_)[n].next) {
        const Node& child = (*tree_)[n];
        if (isOnScreen(child)) {
            continue;
        }
        area.content_end = glm::max(area.content_end, child.pos + child.size + place.padding.end);
        if (is_free) {
            area.content_begin = glm::min(area.content_begin, child.pos - place.padding.start);
        }
        if (child.spec.first && !middle) {
            middle = child.pos + child.size * 0.5F;
        }
    }
    if (!area.spec.letters.empty()) {
        area.content_end.y = std::max(area.content_end.y, place.padding.start.y + area.text.height() * area.font_size + place.padding.end.y);
    }

    const bool begins = std::exchange(area.is_at_beginning, false);
    area.zoom = std::clamp(begins ? 1.0F : area.zoom, area.spec.zoom.x, area.spec.zoom.y);
    if (begins) {
        area.scrolled = is_free ? middle.value_or((area.content_begin + area.content_end) * 0.5F) - area.size * 0.5F / area.zoom : vec2f{0.0F};
    }
    const vec2f begin = area.scrollBegin();
    const vec2f end = area.scrollEnd();
    for (const int axis : {X, Y}) {
        area.scrolled[axis] = area.scrolls(axis) ? std::clamp(area.scrolled[axis], begin[axis], end[axis]) : 0.0F;
    }
}
}  // namespace mle::ui
