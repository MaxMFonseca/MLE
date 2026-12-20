#include "Painter.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "mle/core/Assert.h"
#include "mle/utils/String.h"

namespace mle::ui {
void Painter::setScreen(vec2f size, f32 pixels) {
    frame_.size = size;
    pixels_ = pixels;
}

void Painter::clear() {
    frame_.quads.clear();
    frame_.places.clear();
}

Painter& Painter::at(const Moving<vec3f>& place, vec2f beside) {
    const bool is_same = !frame_.places.empty() && frame_.places.back().at.before == place.before && frame_.places.back().at.now == place.now;
    if (!is_same) {
        frame_.places.push_back({.at = place});
    }
    beside_ = beside * pixels_;
    return *this;
}

void Painter::add(UiQuad quad, const Color& color, f32 opacity) {
    MLE_ASSERT(!frame_.places.empty(), "Painter::at() comes first");
    quad.colors = vec4u{color.asABGR()};
    quad.opacity = std::clamp(opacity, 0.0F, 1.0F);
    quad.place = as<u32>(frame_.places.size());
    if (quad.opacity > 0.0F) {
        frame_.quads.push_back(quad);
    }
}

Painter& Painter::box(vec2f size, const BoxLook& look) {
    const vec2f half = glm::max(glm::round(size * pixels_), vec2f{1.0F}) * 0.5F;
    const vec2f begin = glm::floor(beside_ - half + 0.5F);  // round() goes the other way below 0, and a frame would be thicker on one side.
    UiQuad quad{};
    quad.kind = UI_BOX;
    quad.rect = quad.shape = {begin, begin + (half * 2.0F)};
    quad.radius = look.radius * pixels_;
    quad.border = look.border > 0.0F ? std::max(std::round(look.border * pixels_), 1.0F) : 0.0F;
    quad.border_color = look.border_color.asABGR();
    quad.filled = 1.0F;
    add(quad, look.color, look.opacity);
    return *this;
}

Painter& Painter::bar(vec2f size, f32 filled, const BarLook& look) {
    const f32 edge = std::max(std::round(pixels_), 1.0F) / pixels_;
    box(size + (2.0F * edge), {.color = look.back, .radius = look.radius > 0.0F ? look.radius + edge : 0.0F, .opacity = look.opacity});
    const usize count = frame_.quads.size();
    box(size, {.color = look.color, .radius = look.radius, .opacity = look.opacity});
    if (frame_.quads.size() > count) {
        frame_.quads.back().filled = filled > 0.0F ? std::min(filled, 1.0F) : 0.0F;
    }
    return *this;
}

Painter& Painter::text(std::string_view text, const TextLook& look) {
    if (letters_ == nullptr || look.size <= 0.0F) {
        return *this;
    }
    glyphs_.clear();
    f32 width = 0.0F;
    Fonts::Letter before{};
    for (usize i = 0; i < text.size();) {
        const auto letter = fonts_->letter(font_, look.bold, nextChar(text, i));
        width += glyphs_.empty() ? 0.0F : fonts_->kerning(before, letter);
        glyphs_.push_back({.place = letters_->find(*fonts_, letter.face, letter.glyph), .x = width});
        width += letter.width;
        before = letter;
    }
    const f32 size = look.size * pixels_;
    const f32 left = beside_.x - (0.5F * width * size);
    const f32 foot = std::round(beside_.y + ((fonts_->ascent(font_) - (0.5F * fonts_->lineHeight(font_))) * size));
    UiQuad quad{};
    quad.kind = UI_LETTER;
    quad.soft = size / Fonts::FIELD_SIZE;
    quad.filled = 1.0F;
    const auto paint = [&](const Color& color, f32 wider) {
        quad.border = wider;
        for (const Glyph& glyph : glyphs_) {
            if (glyph.place != nullptr) {
                const vec2f at{left + (glyph.x * size), foot};
                quad.rect = quad.shape = {at + (glyph.place->begin * size), at + (glyph.place->end * size)};
                quad.uv = glyph.place->uv;
                add(quad, color, look.opacity);
            }
        }
    };
    if (const f32 outline = std::min(look.outline * pixels_, mostOutline(size)); outline > 0.0F) {
        paint(look.outline_color, outline);
    }
    paint(look.color, 0.0F);
    return *this;
}
}  // namespace mle::ui
