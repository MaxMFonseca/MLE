#include "Color.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

#include "mle/core/Logger.h"
#include "mle/lua/Utils.h"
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

/// Numbers above 1 mean that the whole color counts from 0 to 255.
Color fromNumbers(vec3f rgb, std::optional<f32> alpha) {
    const bool bytes = rgb.r > 1.0F || rgb.g > 1.0F || rgb.b > 1.0F;
    const f32 a = alpha.value_or(1.0F);
    return Color{bytes ? rgb / 255.0F : rgb, a > 1.0F ? a / 255.0F : a};
}

std::optional<f32> getNumber(const sol::table& table, const auto& key) {
    const sol::object v = table[key];
    return v.get_type() == sol::type::number ? std::optional{v.as<f32>()} : std::nullopt;
}

std::optional<Color> fromTable(const sol::table& table) {
    const auto rgb = [&](const auto& kr, const auto& kg, const auto& kb, const auto& ka) -> std::optional<Color> {
        if (!getNumber(table, kr)) {
            return std::nullopt;
        }
        return fromNumbers({*getNumber(table, kr), getNumber(table, kg).value_or(0.0F), getNumber(table, kb).value_or(0.0F)}, getNumber(table, ka));
    };

    if (const auto h = getNumber(table, "h")) {
        return Color::fromHSVA({*h, getNumber(table, "s").value_or(0.0F), getNumber(table, "v").value_or(0.0F), getNumber(table, "a").value_or(1.0F)});
    }
    if (const auto named = rgb("r", "g", "b", "a")) {
        return named;
    }
    return rgb(1, 2, 3, 4);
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

Color Color::fromLua(const sol::object& object) {
    const auto type = object.valid() ? object.get_type() : sol::type::lua_nil;
    switch (type) {
        case sol::type::number: {
            const auto n = object.as<f64>();
            if (n >= 0.0 && n <= as<f64>(max<u32>()) && std::floor(n) == n) {
                return Color{as<u32>(n)};
            }
            break;
        }
        case sol::type::string:
            return fromString(object.as<std::string_view>());
        case sol::type::table:
            if (const auto color = fromTable(object.as<sol::table>())) {
                return *color;
            }
            break;
        case sol::type::userdata:
            if (object.is<Color>()) {
                return object.as<Color>();
            }
            if (object.is<vec4u>()) {
                return Color{object.as<vec4u>()};
            }
            if (object.is<vec4f>()) {
                return Color{object.as<vec4f>()};
            }
            if (object.is<vec3u>()) {
                return Color{object.as<vec3u>()};
            }
            if (object.is<vec3f>()) {
                return Color{object.as<vec3f>()};
            }
            break;
        default:
            break;
    }
    MLE_W("Not a color: a Lua value of type {}", type);
    return MAGENTA;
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
