#pragma once

#include <expected>
#include <optional>
#include <sol/forward.hpp>
#include <string>
#include <vector>

#include "mle/assets/AssetHnd.h"
#include "mle/core/FileName.h"
#include "mle/utils/Color.h"

namespace mle {
namespace lua {
class TableReader;
}

/// A color, or { from, to } on the way through a life. Linear, unlike in the file.
struct ColorWay {
    Color from = Color::WHITE;
    Color to = Color::WHITE;

    static std::expected<ColorWay, std::string> fromLua(const sol::object& v);
};

/// Particles of one kind in an effect. { a, b } is random for each of them, or the way from the start of a life to its end.
struct EffectPart {
    /// White on nothing, because the color comes later. Without a picture it is a soft dot.
    std::optional<FileName> image{};
    u32 frames = 1;             ///< Pictures side by side in this one. A life goes through all of them.
    u32 burst = 0;              ///< At the start
    f32 per_second = 0.0F;      ///< Until the end
    f32 per_meter = 0.0F;       ///< Of the way of the effect. So a fast one leaves a trail without gaps, too.
    vec2f life{0.5F};           ///< Random. Seconds
    vec2f speed{0.0F};          ///< Random. Meters per second
    f32 cone = 180.0F;          ///< Degrees between the direction of the effect and the particles that are farthest from it. 180 is all around.
    f32 radius = 0.0F;          ///< They begin somewhere in a ball of this size.
    f32 drag = 0.0F;            ///< Part of the speed that the air takes in a second. 0: none
    f32 gravity = 0.0F;         ///< Upwards, so sparks have -9 and smoke has 1.
    vec2f size{0.1F};           ///< Way. Meters
    f32 stretch = 0.0F;         ///< Longer by so many seconds of its way
    vec2f turn{0.0F, 360.0F};   ///< Random. Degrees at the start. What is stretched lies in the direction of its way.
    vec2f spin{0.0F};           ///< Random. Degrees per second
    ColorWay color{};           ///< Way. Times the color of the effect
    vec2f opacity{1.0F, 0.0F};  ///< Way
    f32 glow = 1.0F;            ///< Times the color. Above 1 it is bright like fire.
    f32 cover = 0.0F;           ///< 0 only adds light, and 1 hides what is behind it.
    f32 lit = 0.0F;             ///< 0 has light of its own, like fire, and 1 is only seen in the light of its place, like smoke.

    TextureHnd picture{};

    void read(lua::TableReader& r);
};

/// What effects/<name>.lua says.
struct EffectLook {
    /// The light of the whole effect. It does not depend on how many particles there are.
    struct Light {
        Color color = Color::WHITE;
        f32 power = 1.0F;  ///< One meter away, like that of a white card in full light
        f32 size = 0.3F;   ///< Radius
        f32 fades = 0.3F;  ///< Seconds until it is gone, from the start of a burst or from the end

        void read(lua::TableReader& r);
    };

    f32 importance = 1.0F;  ///< When there are too many particles, less important effects get fewer first.
    f32 lasts = 0.0F;       ///< Seconds in which per_second goes on after play()
    std::optional<Light> light;
    std::vector<EffectPart> parts;

    void read(lua::TableReader& r);
};
}  // namespace mle
