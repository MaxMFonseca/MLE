#pragma once

#include <sol/forward.hpp>
#include <string_view>
#include <vector>

#include "mle/core/Result.h"
#include "mle/utils/Utils.h"

namespace mle {
/// An RGBA color as it is picked and shown: gamma-encoded (sRGB), from 0 to 1.
/// Call toLinear() before calculating with light.
struct Color : vec4f {
    static constexpr u32 MAX_U8 = 255U;

    constexpr Color() :
        vec4f{0.0F} {}
    constexpr explicit Color(vec4f rgba) :
        vec4f{rgba} {}
    constexpr explicit Color(vec3f rgb, f32 alpha = 1.0F) :
        vec4f{rgb, alpha} {}
    constexpr explicit Color(f32 r, f32 g, f32 b, f32 alpha = 1.0F) :
        vec4f{r, g, b, alpha} {}

    // Whole numbers go from 0 to 255.
    constexpr explicit Color(u32 r, u32 g, u32 b, u32 alpha = MAX_U8) :
        vec4f{fromU8(r), fromU8(g), fromU8(b), fromU8(alpha)} {}
    constexpr explicit Color(vec4u rgba) :
        Color{rgba.r, rgba.g, rgba.b, rgba.a} {}
    constexpr explicit Color(vec3u rgb, f32 alpha = 1.0F) :
        vec4f{fromU8(rgb.r), fromU8(rgb.g), fromU8(rgb.b), alpha} {}
    /// 0xRRGGBBAA
    constexpr explicit Color(u32 hex) :
        Color{(hex >> 24U) & MAX_U8, (hex >> 16U) & MAX_U8, (hex >> 8U) & MAX_U8, hex & MAX_U8} {}

    explicit Color(std::string_view str) :
        Color{fromString(str)} {}
    explicit Color(const sol::object& object) :
        Color{fromLua(object)} {}

    /// "#RGB", "#RRGGBB", "#RRGGBBAA" or "0xRRGGBBAA"
    static Expected<Color> parse(std::string_view str);
    // These two warn about a wrong color and return MAGENTA, so it is easy to see.
    static Color fromString(std::string_view str);
    /// A string, a number 0xRRGGBBAA, a list or a table with r, g, b or h, s, v.
    static Color fromLua(const sol::object& object);

    /// Hue from 0 to 360, saturation, value and alpha from 0 to 1.
    static Color fromHSVA(vec4f hsva);
    [[nodiscard]] vec4f toHSVA() const;
    [[nodiscard]] vec3f toHSV() const { return vec3f{toHSVA()}; }

    static Color random();
    /// a when factor is 0, b when it is 1.
    static Color mix(const Color& a, const Color& b, f32 factor) { return Color{glm::mix<4, f32>(a, b, factor)}; }
    /// count colors from a to b in equal steps.
    static std::vector<Color> lerpCount(const Color& a, const Color& b, usize count);

    [[nodiscard]] Color toLinear() const;
    [[nodiscard]] Color toSRGB() const;
    /// Scales the brightness. A factor below 1 makes it darker.
    [[nodiscard]] Color lighten(f32 factor) const;
    [[nodiscard]] constexpr Color withA(f32 new_a) const { return Color{r, g, b, new_a}; }

    [[nodiscard]] u32 asRGBA() const;  ///< 0xRRGGBBAA
    [[nodiscard]] u32 asARGB() const;  ///< 0xAARRGGBB
    [[nodiscard]] u32 asABGR() const;  ///< 0xAABBGGRR, which is R, G, B, A in memory

    /// Leaves alpha alone.
    constexpr Color operator*(f32 scalar) const { return Color{r * scalar, g * scalar, b * scalar, a}; }
    constexpr Color operator+(const Color& other) const { return Color{r + other.r, g + other.g, b + other.b, a + other.a}; }

    static const Color ZERO;  ///< Transparent black.
    static const Color BLACK;
    static const Color WHITE;
    static const Color RED;
    static const Color GREEN;
    static const Color BLUE;
    static const Color MAGENTA;
    static const Color YELLOW;
    static const Color CYAN;
    static const Color GRAY;
    static const Color LIGHT_GRAY;
    static const Color DARK_GRAY;

  private:
    static constexpr f32 fromU8(u32 v) { return as<f32>(v) / 255.0F; }
};

// Known at compile time, so they are safe to use before main().
inline constexpr Color Color::ZERO{};
inline constexpr Color Color::BLACK{0.0F, 0.0F, 0.0F};
inline constexpr Color Color::WHITE{1.0F, 1.0F, 1.0F};
inline constexpr Color Color::RED{1.0F, 0.0F, 0.0F};
inline constexpr Color Color::GREEN{0.0F, 1.0F, 0.0F};
inline constexpr Color Color::BLUE{0.0F, 0.0F, 1.0F};
inline constexpr Color Color::MAGENTA{1.0F, 0.0F, 1.0F};
inline constexpr Color Color::YELLOW{1.0F, 1.0F, 0.0F};
inline constexpr Color Color::CYAN{0.0F, 1.0F, 1.0F};
inline constexpr Color Color::GRAY{0.4F, 0.4F, 0.4F};
inline constexpr Color Color::LIGHT_GRAY{0.75F, 0.75F, 0.75F};
inline constexpr Color Color::DARK_GRAY{0.1F, 0.1F, 0.1F};
}  // namespace mle

namespace fmt {
template <>
struct formatter<mle::Color> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::Color& color, FormatContext& ctx) const {
        return format_to(ctx.out(), "[[r:{}, g:{}, b:{}, a:{}] [hex:#{:08X}]]", color.r, color.g, color.b, color.a, color.asRGBA());
    }
};
}  // namespace fmt
