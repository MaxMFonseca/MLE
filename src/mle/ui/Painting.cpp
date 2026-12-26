#include "Painting.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <ranges>
#include <utility>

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

void Painting::paint(std::span<const Stage::Part* const> parts, vec2f size, f32 pixels) {
    frame_.quads.clear();
    images_.clear();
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
    if (item.is_in_world || item.box.isEmpty()) {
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
    if (!node.spec.letters.empty()) {
        UiQuad inner = plain;
        inner.clip = clipOf(item.inner_clip);
        paintText(item, inner);
    }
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
    // All of them first, so that none lies on a letter beside it. A distance field ends somewhere, and there an outline needs half a pixel more.
    const f32 most = std::min(size * WIDEST_OUTLINE, (as<f32>(Fonts::FIELD_ROOM) * size / Fonts::FIELD_SIZE) - 0.5F);
    if (const f32 outline = std::min(item.look.outline * scale, most); outline > 0.0F) {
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
    const vec4u all = quad.colors | (quad.border > 0.0F ? vec4u{quad.border_color} : vec4u{0U});
    constexpr u32 ALPHA = 0xFF000000U;
    if (quad.opacity <= 0.0F || ((all.x | all.y | all.z | all.w) & ALPHA) == 0) {
        return;
    }
    const vec4f box = quad.kind == UI_SHADOW ? larger(quad.rect, quad.soft) : quad.rect;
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
