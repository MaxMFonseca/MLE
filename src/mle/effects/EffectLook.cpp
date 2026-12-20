#include "EffectLook.h"

#include "mle/assets/Assets.h"
#include "mle/lua/Sol.h"
#include "mle/lua/TableReader.h"

namespace mle {
std::expected<ColorWay, std::string> ColorWay::fromLua(const sol::object& v) {
    if (const auto one_r = lua::to<Color>(v)) {
        return ColorWay{.from = one_r->toLinear(), .to = one_r->toLinear()};
    }
    if (const auto two_r = lua::to<std::vector<Color>>(v); two_r && two_r->size() == 2) {
        return ColorWay{.from = two_r->front().toLinear(), .to = two_r->back().toLinear()};
    }
    return lua::detail::expectedGot(R"(a color, or two like { "#fff0c0", "red" })", v);
}

void EffectPart::read(lua::TableReader& r) {
    constexpr f64 MOST = 4096;  // More is a typo, and would only be slow.
    r.opt("image", image);
    r.opt("frames", frames, {.min = 1, .max = 64});
    r.opt("burst", burst, {.max = MOST});
    r.opt("per_second", per_second, {.min = 0, .max = MOST});
    r.opt("per_meter", per_meter, {.min = 0, .max = 100});
    r.opt("life", life, {.min = 0.01, .max = 60});
    r.opt("speed", speed, {.min = 0, .max = 1000});
    r.opt("cone", cone, {.min = 0, .max = 180});
    r.opt("radius", radius, {.min = 0, .max = 100});
    r.opt("drag", drag, {.min = 0, .max = 100});
    r.opt("gravity", gravity, {.min = -100, .max = 100});
    r.opt("size", size, {.min = 0, .max = 100});
    r.opt("stretch", stretch, {.min = 0, .max = 10});
    r.opt("turn", turn);
    r.opt("spin", spin);
    r.opt("color", color);
    r.opt("opacity", opacity, {.min = 0, .max = 1});
    r.opt("glow", glow, {.min = 0, .max = 10000});
    r.opt("cover", cover, {.min = 0, .max = 1});
    r.opt("lit", lit, {.min = 0, .max = 1});
    if (burst == 0 && per_second == 0.0F && per_meter == 0.0F) {
        r.fail("burst", "needs a number, or per_second or per_meter, or there is nothing to see");
    }
    if (image) {
        picture = Assets::i().texture(image->text);
    }
}

void EffectLook::Light::read(lua::TableReader& r) {
    r.opt("color", color);
    r.opt("power", power, {.min = 0, .max = 100000});
    r.opt("size", size, {.min = 0.01, .max = 100});
    r.opt("fades", fades, {.min = 0.01, .max = 60});
}

void EffectLook::read(lua::TableReader& r) {
    r.opt("importance", importance, {.min = 0.01, .max = 100});
    r.opt("lasts", lasts, {.min = 0, .max = 600});
    r.opt("light", light);
    r.opt("parts", parts);
    if (parts.empty() && !light) {
        r.fail("parts", "needs a part, or a light");
    }
}
}  // namespace mle
