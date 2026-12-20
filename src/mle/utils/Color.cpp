#include "Color.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

#include "mle/core/Logger.h"
#include "mle/utils/RNG.h"

namespace mle {
namespace {
u32 toU8(f32 v) {
    return as<u32>(std::lround(std::clamp(v, 0.0F, 1.0F) * 255.0F));
}

f32 toLinear(f32 v) {
    return v <= 0.04045F ? v / 12.92F : std::pow((v + 0.055F) / 1.055F, 2.4F);
}

f32 toSRGB(f32 v) {
    return v <= 0.0031308F ? v * 12.92F : (1.055F * std::pow(v, 1.0F / 2.4F)) - 0.055F;
}
}  // namespace

Expected<Color> Color::parse(std::string_view str) {
    if (str.starts_with('#')) {
        str.remove_prefix(1);
    } else if (str.starts_with("0x") || str.starts_with("0X")) {
        str.remove_prefix(2);
        if (str.size() != 8) {
            return std::unexpected(Result::PARSE_ERROR);
        }
    } else {
        return std::unexpected(Result::PARSE_ERROR);
    }

    u32 hex = 0;
    const auto* end = str.data() + str.size();
    if (const auto [ptr, ec] = std::from_chars(str.data(), end, hex, 16); ec != std::errc{} || ptr != end) {
        return std::unexpected(Result::PARSE_ERROR);
    }
    switch (str.size()) {
        case 3:  // Every digit counts twice: #F80 is #FF8800
            return Color{((hex >> 8U) & 0xFU) * 17U, ((hex >> 4U) & 0xFU) * 17U, (hex & 0xFU) * 17U};
        case 6:
            return Color{(hex << 8U) | MAX_U8};
        case 8:
            return Color{hex};
        default:
            return std::unexpected(Result::PARSE_ERROR);
    }
}

Color Color::fromString(std::string_view str) {
    const auto color_r = parse(str);
    if (!color_r.has_value()) {
        MLE_W("Not a color: '{}'. Use #RGB, #RRGGBB or #RRGGBBAA.", str);
        return MAGENTA;
    }
    return color_r.value();
}

Color Color::random() {
    auto& rng = ThreadRNG::i();
    return Color{rng.rngf(), rng.rngf(), rng.rngf()};
}

u32 Color::asRGBA() const {
    return (toU8(r) << 24U) | (toU8(g) << 16U) | (toU8(b) << 8U) | toU8(a);
}

u32 Color::asARGB() const {
    return (toU8(a) << 24U) | (toU8(r) << 16U) | (toU8(g) << 8U) | toU8(b);
}

u32 Color::asABGR() const {
    return (toU8(a) << 24U) | (toU8(b) << 16U) | (toU8(g) << 8U) | toU8(r);
}

Color Color::toLinear() const {
    return Color{mle::toLinear(r), mle::toLinear(g), mle::toLinear(b), a};
}

Color Color::toSRGB() const {
    return Color{mle::toSRGB(r), mle::toSRGB(g), mle::toSRGB(b), a};
}

Color Color::fromHSVA(vec4f hsva) {
    // Every channel rises, stays and falls along the hue circle, a third of the circle apart.
    const auto channel = [&](f32 offset) {
        const f32 k = std::fmod(std::fmod(offset + (hsva.x / 60.0F), 6.0F) + 6.0F, 6.0F);
        return hsva.z * (1.0F - (hsva.y * std::max(0.0F, std::min({k, 4.0F - k, 1.0F}))));
    };
    return Color{channel(5.0F), channel(3.0F), channel(1.0F), hsva.w};
}

vec4f Color::toHSVA() const {
    const f32 max_component = std::max({r, g, b});
    const f32 delta = max_component - std::min({r, g, b});
    if (delta <= 0.0F || max_component <= 0.0F) {
        return {0.0F, 0.0F, max_component, a};
    }

    f32 h = 0.0F;
    if (max_component == r) {
        h = (g - b) / delta;
    } else if (max_component == g) {
        h = ((b - r) / delta) + 2.0F;
    } else {
        h = ((r - g) / delta) + 4.0F;
    }
    h *= 60.0F;
    return {h < 0.0F ? h + 360.0F : h, delta / max_component, max_component, a};
}

Color Color::lighten(f32 factor) const {
    auto hsva = toHSVA();
    hsva.z *= factor;
    return fromHSVA(hsva);
}

std::vector<Color> Color::lerpCount(const Color& a, const Color& b, usize count) {
    if (count == 1) {
        return {mix(a, b, 0.5F)};
    }
    std::vector<Color> ret;
    ret.reserve(count);
    for (usize i = 0; i < count; ++i) {
        ret.push_back(mix(a, b, as<f32>(i) / as<f32>(count - 1)));
    }
    return ret;
}
}  // namespace mle
