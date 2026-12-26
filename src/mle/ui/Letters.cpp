#include "Letters.h"

#include <algorithm>

#include "mle/core/Logger.h"

namespace mle::ui {
const Letters::Place* Letters::find(const Fonts& fonts, u16 face, u32 glyph) {
    const auto [entry, is_new] = places_.try_emplace(u64{face} << 32U | glyph);
    Place& place = entry->second;
    if (is_new) {
        auto field = fonts.field(face, glyph);
        if (next_.x + field.size.x > SIZE) {
            next_ = {0, next_.y + std::exchange(height_, 0)};
        }
        if (field.size.y > 0 && next_.y + field.size.y > SIZE) {
            if (!std::exchange(is_full_, true)) {
                MLE_E("The UI shows so many different letters that there is no more room for new ones. They are missing until the next start.");
            }
            return nullptr;
        }
        if (field.size.x > 0) {
            const vec2f begin{next_};
            const vec2f size{field.size};
            place = {.uv = vec4f{begin, begin + size} / as<f32>(SIZE),
                     .begin = vec2f{field.corner} / Fonts::FIELD_SIZE,
                     .end = (vec2f{field.corner} + size) / Fonts::FIELD_SIZE};
            new_.push_back({.field = std::move(field), .corner = next_});
            next_.x += as<u32>(size.x);
            height_ = std::max(height_, as<u32>(size.y));
        }
    }
    return place.end.x > place.begin.x ? &place : nullptr;
}
}  // namespace mle::ui
