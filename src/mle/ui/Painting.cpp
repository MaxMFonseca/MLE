#include "Painting.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <ranges>
#include <utility>

#include "Field.h"
#include "Fonts.h"
#include "Images.h"
#include "Tree.h"

namespace mle::ui {
namespace {
constexpr u32 SHADOW_COLOR = 0x80000000U;
// In units
constexpr f32 RING_WIDTH = 2.0F;
constexpr f32 RING_ROOM = 4.0F;
constexpr f32 KEY_RADIUS = 4.0F;
constexpr f32 KEY_BORDER = 1.0F;
constexpr f32 WIDEST_OUTLINE = 1.0F / 6.0F;  // Of the letters

vec2f sizeOf(const vec4f& box) {
    return {box.z - box.x, box.w - box.y};
}
vec4f larger(const vec4f& box, f32 room) {
    return box + vec4f{-room, -room, room, room};
}
/// Whole pixels, and at least one when there is a border
f32 borderOf(f32 width) {
    return width > 0.0F ? std::max(1.0F, std::round(width)) : 0.0F;
}
}  // namespace

f32 mostOutline(f32 size) {
    // A distance field ends somewhere, and there an outline needs half a pixel more.
    return std::min(size * WIDEST_OUTLINE, (as<f32>(Fonts::FIELD_ROOM) * size / Fonts::FIELD_SIZE) - 0.5F);
}

vec2f FramePlace::shift(const Moving<Camera>& camera, f32 alpha, vec2f size) const {
    constexpr vec2f AWAY{-1e6F};
    const auto pixel = camera.at(alpha).project(at.at(alpha), size);
    if (!pixel || !std::isfinite(pixel->x + pixel->y)) {
        return AWAY;
    }
    const bool stands =
        at.before == at.now && camera.before.pos == camera.now.pos && camera.before.turn == camera.now.turn && camera.before.fov == camera.now.fov;
    const vec2f ret = *pixel - from;
    return stands ? glm::round(ret) : ret;
}

void Painting::paint(std::span<const Stage::Part* const> parts, vec2f size, f32 pixels) {
    frame_.quads.clear();
    images_.clear();
    frame_.places.clear();
    place_nodes_.clear();
    frame_.clips.assign(1, {});
    frame_.size = size;
    pixels_ = pixels;
    for (const auto* const part : parts) {
        first_clip_ = as<u32>(frame_.clips.size());
        for (const auto& clip : part->clips | std::views::drop(1)) {
            const vec4f seen = glm::round(vec4f{clip.seen.pos, clip.seen.end()} * pixels_);  // Maybe nothing
            frame_.clips.push_back({.shape = snapped(clip.box), .seen = seen, .radius = clip.radius * pixels_});
        }
        for (const auto& item : part->items) {
            paintItem(item);
        }
    }
}

void Painting::paintItem(const Stage::Item& item) {
    UiQuad quad{};
    quad.uv = {0.0F, 0.0F, 1.0F, 1.0F};
    quad.radius = item.look.radius * item.box.scale * pixels_;
    quad.filled = 1.0F;
    quad.opacity = item.look.opacity;
    quad.clip = clipOf(item.clip);
    if (item.kind == Stage::Item::Kind::COVER) {
        quad.rect = quad.shape = {0.0F, 0.0F, frame_.size};
        quad.radius = 0.0F;
        quad.colors = std::bit_cast<vec4u>(item.look.background);
        add(quad);
        return;
    }
    if (item.world != NONE) {
        quad.place = placeOf(item.world);
    }
    if (item.box.isEmpty()) {
        if (item.kind == Stage::Item::Kind::ELEMENT) {  // A line that goes straight to the right has no height.
            paintLine(item, quad);
        }
        return;
    }
    quad.rect = quad.shape = snapped(item.box);
    switch (item.kind) {
        case Stage::Item::Kind::BAR:
            quad.radius = std::max(frame_.size.x, frame_.size.y);  // As round as it gets
            quad.colors = vec4u{colors_.scroll_bar};
            add(quad);
            break;
        case Stage::Item::Kind::RING:
            quad.rect = quad.shape = larger(quad.rect, std::round(RING_ROOM * pixels_));
            quad.radius += quad.radius > 0.0F ? RING_ROOM * pixels_ : 0.0F;
            quad.border = borderOf(RING_WIDTH * pixels_);
            quad.border_color = colors_.ring;
            add(quad);
            break;
        default:
            paintElement(item, quad);
            break;
    }
}

void Painting::paintElement(const Stage::Item& item, UiQuad quad) {
    const Node& node = (*ci_.tree)[item.id.node];
    const Look& look = item.look;
    const f32 scale = item.box.scale * pixels_;
    const UiQuad plain = quad;
    if (look.shadow > 0.0F) {
        UiQuad shadow = quad;
        shadow.kind = UI_SHADOW;
        shadow.colors = vec4u{SHADOW_COLOR};
        shadow.soft = look.shadow * scale;
        add(shadow);
    }

    // The border lies over the picture. Without one it is a part of the background.
    const bool has_picture = node.spec.image != 0 && ci_.images->size(node.spec.image).x > 0.0F;
    UiQuad border = quad;
    border.border = borderOf(look.border * scale);
    border.border_color = look.border_color;
    quad.colors = std::bit_cast<vec4u>(look.background);
    quad.filled = look.filled;
    quad.filled_from = as<u32>(node.spec.filled_from);
    if (!has_picture) {
        quad.border = border.border;
        quad.border_color = border.border_color;
    }
    add(quad);
    if (has_picture) {
        quad.kind = UI_PICTURE;
        quad.colors = vec4u{look.tint};
        paintImage(node, scale, quad);
        add(border);
    }
    paintLine(item, plain);
    if (field_ != nullptr && field_->isActive() && field_->id() == item.id) {
        UiQuad inner = plain;
        inner.clip = clipOf(item.inner_clip);
        paintField(item, inner);
    } else if (!node.spec.letters.empty()) {
        UiQuad inner = plain;
        inner.clip = clipOf(item.inner_clip);
        paintText(item, inner);
    }
}

void Painting::paintLine(const Stage::Item& item, UiQuad quad) {
    const Spec& spec = (*ci_.tree)[item.id.node].spec;
    if (spec.line_points == 0 || spec.thickness <= 0.0F) {
        return;
    }
    const f32 scale = item.box.scale * pixels_;
    const auto point = [&](usize i) { return (item.box.pos * pixels_) + (spec.line.at(i) * scale); };
    const std::array points{point(0), point(1), spec.line_points > 2 ? point(2) : point(1), spec.line_points > 2 ? point(3) : point(1)};
    quad.kind = UI_LINE;
    quad.uv = {points[0], points[1]};
    quad.colors = std::bit_cast<vec4u>(vec4f{points[2], points[3]});
    quad.border_color = item.look.color;
    quad.soft = std::max(spec.thickness * scale, 1.0F);
    quad.radius = 0.0F;
    quad.filled_from = 1;
    if (spec.line_points > 2) {
        // The curve is never farther from its pieces than this part of the way that its points are bent.
        const f32 bent = std::max(glm::length(points[0] - (2.0F * points[1]) + points[2]), glm::length(points[1] - (2.0F * points[2]) + points[3]));
        constexpr f32 MOST = 64.0F;
        constexpr f32 OFF = 0.1F;  // Pixels
        quad.filled_from = as<u32>(std::clamp(std::ceil(std::sqrt(0.75F * bent / OFF)), 1.0F, MOST));
        if (quad.filled_from == 1) {
            quad.uv = {points[0], points[3]};
        }
    }
    const vec2f begin = glm::min(glm::min(points[0], points[1]), glm::min(points[2], points[3]));
    const vec2f end = glm::max(glm::max(points[0], points[1]), glm::max(points[2], points[3]));
    quad.rect = quad.shape = larger({begin, end}, (0.5F * quad.soft) + 1.0F);
    add(quad);
}

void Painting::paintField(const Stage::Item& item, const UiQuad& base) {
    constexpr u32 SELECTED = 0x60000000U;
    constexpr u32 NO_ALPHA = 0x00FFFFFFU;
    constexpr f32 COMPOSED_LINE = 1.5F;
    const Node& node = (*ci_.tree)[item.id.node];
    const Text& text = field_->text();
    const f32 scale = item.box.scale * pixels_;
    const f32 size = node.font_size * scale;
    const vec2f corner = item.box.pos * pixels_;
    const auto box = [&](const Box& place, u32 color) {
        UiQuad quad = base;
        const vec2f begin = glm::round(corner + (place.pos * scale));
        quad.rect = quad.shape = {begin, glm::max(begin + 1.0F, glm::round(corner + (place.end() * scale)))};
        quad.radius = 0.0F;
        quad.colors = vec4u{color};
        add(quad);
    };
    for (const Box& selected : field_->selection()) {
        box(selected, (colors_.ring & NO_ALPHA) | SELECTED);
    }
    const auto letters = [&](u32 color, f32 outline) {
        UiQuad letter = base;
        letter.radius = 0.0F;
        letter.border = outline;
        letter.colors = vec4u{color};
        const auto lines = text.lines();
        const auto places = text.places();
        for (usize i = 0; i < lines.size(); ++i) {
            const vec2f begin = corner + (field_->placeOf(i) * scale);
            const f32 foot = std::round(begin.y + (text.ascent() * size));
            for (u32 k = lines[i].begin; k < lines[i].end; ++k) {
                paintLetter(letter, places[k].face, places[k].glyph, {begin.x + (as<f32>(places[k].x - places[lines[i].begin].x) * size), foot}, size);
            }
        }
    };
    if (const f32 outline = std::min(item.look.outline * scale, mostOutline(size)); outline > 0.0F) {
        letters(item.look.outline_color, outline);
    }
    letters(item.look.color, 0.0F);
    for (Box composed : field_->composition()) {
        composed.pos.y = composed.end().y - COMPOSED_LINE;
        composed.size.y = COMPOSED_LINE;
        box(composed, item.look.color);
    }
    if (const auto caret = field_->caret()) {
        box(*caret, item.look.color);
    }
}

u32 Painting::placeOf(u32 node) {
    const auto found = std::ranges::find(place_nodes_, node);
    if (found != place_nodes_.end()) {
        return as<u32>(found - place_nodes_.begin()) + 1;
    }
    const Node& one = (*ci_.tree)[node];
    place_nodes_.push_back(node);
    frame_.places.push_back({.at = one.spec.place.world, .from = one.size * vec2f{0.5F, 1.0F} * pixels_});  // Its lower middle
    return as<u32>(frame_.places.size());
}

void Painting::paintImage(const Node& node, f32 scale, UiQuad quad) {
    const Spec& spec = node.spec;
    const vec2f size = ci_.images->size(spec.image);
    vec2f begin{spec.crop};
    vec2f part = spec.crop.z > 0.0F ? vec2f{spec.crop.z, spec.crop.w} : size;
    const vec4f box = quad.shape;
    quad.picture = pictureOf(spec.image);

    if (spec.slice != Sides{}) {
        // Four lines for each axis: on the screen, and in the picture
        std::array<std::array<f32, 4>, 2> at{};
        std::array<std::array<f32, 4>, 2> from{};
        const vec2f both = spec.slice.start + spec.slice.end;
        const vec2f in_part = glm::min(vec2f{1.0F}, part / glm::max(both, vec2f{0.001F}));
        const vec2f in_box = sizeOf(box) / glm::max(both * in_part * scale, vec2f{0.001F});
        const f32 smaller = std::min({1.0F, in_box.x, in_box.y});
        for (const int axis : {0, 1}) {
            vec2f sides = vec2f{spec.slice.start[axis], spec.slice.end[axis]} * in_part[axis];
            from[axis] = {begin[axis], begin[axis] + sides.x, begin[axis] + part[axis] - sides.y, begin[axis] + part[axis]};
            if (spec.flip.at(as<usize>(axis))) {
                std::ranges::reverse(from[axis]);
                std::swap(sides.x, sides.y);
            }
            sides = glm::round(sides * scale * smaller);
            const f32 end = box[axis + 2];
            at[axis] = {box[axis], box[axis] + sides.x, std::max(box[axis] + sides.x, end - sides.y), end};
        }
        for (usize i = 0; i < 9; ++i) {
            const usize x = i % 3;
            const usize y = i / 3;
            quad.rect = {at[0][x], at[1][y], at[0][x + 1], at[1][y + 1]};
            quad.uv = vec4f{from[0][x], from[1][y], from[0][x + 1], from[1][y + 1]} / vec4f{size, size};
            add(quad);
        }
        return;
    }

    const vec2f share = sizeOf(box) / part;
    if (spec.image_fit == ImageFit::CONTAIN) {
        const vec2f shown = part * std::min(share.x, share.y);
        const vec2f corner = glm::round(vec2f{box} + (sizeOf(box) - shown) * 0.5F);
        quad.rect = {corner, glm::max(corner + 1.0F, glm::round(corner + shown))};
    } else if (spec.image_fit == ImageFit::COVER) {
        const vec2f shown = sizeOf(box) / std::max(share.x, share.y);
        begin += (part - shown) * 0.5F;
        part = shown;
    }
    quad.uv = vec4f{begin, begin + part} / vec4f{size, size};
    if (spec.flip[0]) {
        std::swap(quad.uv.x, quad.uv.z);
    }
    if (spec.flip[1]) {
        std::swap(quad.uv.y, quad.uv.w);
    }
    add(quad);
}

void Painting::paintText(const Stage::Item& item, const UiQuad& base) {
    const Node& node = (*ci_.tree)[item.id.node];
    const f32 scale = item.box.scale * node.zoom * pixels_;
    const f32 size = node.font_size * node.text.shrink() * scale;
    // All of them first, so that none lies on a letter beside it.
    if (const f32 outline = std::min(item.look.outline * scale, mostOutline(size)); outline > 0.0F) {
        paintLetters(item, base, item.look.outline_color, outline);
    }
    paintLetters(item, base, {}, 0.0F);
}

void Painting::paintLetters(const Stage::Item& item, const UiQuad& base, std::optional<u32> color, f32 wider) {
    const Node& node = (*ci_.tree)[item.id.node];
    const Text& text = node.text;
    const Sides& padding = node.spec.place.padding;
    const f32 scale = item.box.scale * node.zoom * pixels_;
    const f32 size = node.font_size * text.shrink() * scale;
    const f32 height = text.lineHeight() * size;
    const auto align = as<u32>(node.spec.place.align);
    const vec2f place{as<f32>(align % 3) * 0.5F, as<f32>(align / 3) * 0.5F};
    const vec2f begin = (item.box.pos * pixels_) + ((padding.start - node.scrolled) * scale);
    const vec2f room = (item.box.size * pixels_) - ((padding.start + padding.end) * scale);
    const auto lines = text.lines();
    const auto places = text.places();

    UiQuad quad = base;
    quad.border = wider;
    quad.radius = 0.0F;
    f32 top = begin.y + (std::max(0.0F, room.y - (as<f32>(lines.size()) * height)) * place.y);
    for (const auto& line : lines) {
        const f32 left = begin.x + (std::max(0.0F, room.x - (line.width * size)) * place.x);
        const f32 foot = std::round(top + (text.ascent() * size));
        const u32 end = std::min(line.end, item.letters);
        for (u32 i = line.begin; i < end; ++i) {
            const Letter& letter = node.spec.letters[i];
            const f32 x = left + (as<f32>(places[i].x - places[line.begin].x) * size);
            const u32 own = letter.color.value_or(item.look.color);
            if (letter.kind == Letter::Kind::LETTER) {
                quad.colors = vec4u{color.value_or(own)};
                paintLetter(quad, places[i].face, places[i].glyph, {x, foot}, size);
            } else if (letter.kind == Letter::Kind::IMAGE && !color) {
                UiQuad icon = base;
                icon.kind = UI_PICTURE;
                icon.radius = 0.0F;
                icon.colors = vec4u{WHITE};
                icon.picture = pictureOf(letter.image);
                const vec2f corner = glm::round(vec2f{x, top + ((height - size) * 0.5F)});
                icon.rect = icon.shape = {corner, corner + std::max(1.0F, std::round(size))};
                add(icon);
            } else if (letter.kind == Letter::Kind::KEY_BEGIN && !color) {
                u32 last = i;
                while (last + 1 < line.end && node.spec.letters[last].kind != Letter::Kind::KEY_END) {
                    ++last;
                }
                UiQuad frame = base;
                frame.border = borderOf(KEY_BORDER * scale);
                frame.border_color = own;
                frame.radius = KEY_RADIUS * scale;
                const f32 behind = left + (as<f32>(places[last].x + places[last].width - places[line.begin].x) * size);
                frame.rect = frame.shape = glm::round(vec4f{x, top, behind, top + height});
                add(frame);
            }
        }
        if (line.tail != 0 && end == line.end) {
            const Letter before = line.end > line.begin ? node.spec.letters[line.end - 1] : Letter{};
            const auto tail = ci_.fonts->letter(node.font, node.bold, line.tail);
            const f32 x = left + ((line.width - tail.width) * size);
            quad.colors = vec4u{color.value_or(before.color.value_or(item.look.color))};
            paintLetter(quad, tail.face, tail.glyph, {x, foot}, size);
        }
        top += height;
    }
}

void Painting::paintLetter(UiQuad quad, u16 face, u32 glyph, vec2f foot, f32 size) {
    if (const auto* const place = letters_.find(*ci_.fonts, face, glyph)) {
        quad.kind = UI_LETTER;
        quad.rect = quad.shape = {foot + (place->begin * size), foot + (place->end * size)};
        quad.uv = place->uv;
        quad.soft = size / Fonts::FIELD_SIZE;
        add(quad);
    }
}

void Painting::add(const UiQuad& quad) {
    const vec4u own = quad.kind == UI_LINE ? vec4u{quad.border_color} : quad.colors;
    const vec4u all = own | (quad.border > 0.0F ? vec4u{quad.border_color} : vec4u{0U});
    constexpr u32 ALPHA = 0xFF000000U;
    if (quad.opacity <= 0.0F || ((all.x | all.y | all.z | all.w) & ALPHA) == 0) {
        return;
    }
    const vec4f box = quad.kind == UI_SHADOW ? larger(quad.rect, quad.soft) : quad.rect;
    if (quad.place != 0 && quad.clip == 0) {  // The render thread knows where it is.
        frame_.quads.push_back(quad);
        return;
    }
    const vec4f seen = quad.clip != 0 ? frame_.clips[quad.clip].seen : vec4f{0.0F, 0.0F, frame_.size};
    if (box.x < seen.z && box.y < seen.w && box.z > seen.x && box.w > seen.y) {
        frame_.quads.push_back(quad);
    }
}

u32 Painting::pictureOf(u32 image) {
    const auto found = std::ranges::find(images_, image);
    if (found == images_.end()) {
        images_.push_back(image);
        return as<u32>(images_.size() - 1);
    }
    return as<u32>(found - images_.begin());
}

vec4f Painting::snapped(const Box& box) const {
    const vec2f begin = glm::round(box.pos * pixels_);
    return {begin, glm::max(begin + 1.0F, glm::round(box.end() * pixels_))};
}
}  // namespace mle::ui
