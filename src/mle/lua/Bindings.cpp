#include "Bindings.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "CVars.h"
#include "Convert.h"
#include "Lua.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

namespace mle::lua {
namespace {
/// Scripts may calculate with numbers that are too large for an i32, and C++ has no result for that. An u32 starts again at 0.
template <glm::length_t N, typename T>
auto wrapping(const glm::vec<N, T>& v) {
    if constexpr (std::is_same_v<T, i32>) {
        return glm::vec<N, u32>{v};
    } else {
        return v;
    }
}

/// The closest number that fits. nan is 0.
i32 toI32(f32 v) {
    return std::isnan(v) ? 0 : as<i32>(std::clamp<f64>(v, std::numeric_limits<i32>::min(), std::numeric_limits<i32>::max()));
}

template <glm::length_t N, typename T>
void addVec(Lua& lua, const std::string& name) {
    using V = glm::vec<N, T>;
    using Other = glm::vec<N, std::conditional_t<std::is_same_v<T, f32>, i32, f32>>;

    const auto from_one = [](T v) { return V{v}; };
    const auto from_other = [](const Other& v) {
        V ret{};
        for (glm::length_t i = 0; i < N; ++i) {
            if constexpr (std::is_same_v<T, i32>) {
                ret[i] = toI32(v[i]);
            } else {
                ret[i] = as<f32>(v[i]);
            }
        }
        return ret;
    };
    auto ut = [&] {
        if constexpr (N == 2) {
            return lua.newUsertype<V>(name, sol::call_constructor, sol::factories(from_one, [](T x, T y) { return V{x, y}; }, from_other));
        } else if constexpr (N == 3) {
            return lua.newUsertype<V>(name, sol::call_constructor, sol::factories(from_one, [](T x, T y, T z) { return V{x, y, z}; }, from_other));
        } else {
            return lua.newUsertype<V>(name, sol::call_constructor, sol::factories(from_one, [](T x, T y, T z, T w) { return V{x, y, z, w}; }, from_other));
        }
    }();
    ut["x"] = sol::readonly(&V::x);
    ut["y"] = sol::readonly(&V::y);
    if constexpr (N > 2) {
        ut["z"] = sol::readonly(&V::z);
    }
    if constexpr (N > 3) {
        ut["w"] = sol::readonly(&V::w);
    }

    using sol::meta_function;
    ut[meta_function::to_string] = [name](const V& v) { return fmt::format("{}({})", name, fmt::join(&v.x, &v.x + N, ", ")); };
    ut[meta_function::equal_to] = [](const V& a, const V& b) { return a == b; };
    ut[meta_function::addition] = [](const V& a, const V& b) { return V{wrapping(a) + wrapping(b)}; };
    ut[meta_function::subtraction] = [](const V& a, const V& b) { return V{wrapping(a) - wrapping(b)}; };
    ut[meta_function::unary_minus] = [](const V& v) { return V{-wrapping(v)}; };
    ut[meta_function::multiplication] =
        sol::overload([](const V& a, T b) { return V{wrapping(a) * wrapping(V{b})}; }, [](T a, const V& b) { return V{wrapping(V{a}) * wrapping(b)}; },
                      [](const V& a, const V& b) { return V{wrapping(a) * wrapping(b)}; });

    if constexpr (std::is_same_v<T, f32>) {
        ut[meta_function::division] = sol::overload([](const V& a, f32 b) -> V { return a / b; }, [](const V& a, const V& b) -> V { return a / b; });
        ut["length"] = [](const V& v) { return glm::length(v); };
        ut["normalized"] = [](const V& v) -> V {
            const f32 length = glm::length(v);
            return length > 0.0F ? v / length : V{0.0F};
        };
        ut["dot"] = [](const V& a, const V& b) { return glm::dot(a, b); };
        ut["distance"] = [](const V& a, const V& b) { return glm::distance(a, b); };
        ut["lerp"] = [](const V& a, const V& b, f32 t) -> V { return glm::mix(a, b, t); };
    }
}

template <typename T>
void addRect(Lua& lua, const std::string& name) {
    using R = Rect<T>;
    const auto from_numbers = [](T x, T y, T width, T height) {
        if constexpr (std::is_same_v<T, i32>) {
            constexpr i32 MAX = 1'000'000'000;  // So position and size together always fit into an i32.
            return R{std::clamp(x, -MAX, MAX), std::clamp(y, -MAX, MAX), std::clamp(width, -MAX, MAX), std::clamp(height, -MAX, MAX)};
        } else {
            return R{x, y, width, height};
        }
    };
    const auto from_vectors = [from_numbers](const vec2<T>& pos, const vec2<T>& size) { return from_numbers(pos.x, pos.y, size.x, size.y); };
    auto ut = lua.newUsertype<R>(name, sol::call_constructor, sol::factories(from_numbers, from_vectors));
    ut["x"] = sol::property(&R::left);
    ut["y"] = sol::property(&R::top);
    ut["width"] = sol::property(&R::width);
    ut["height"] = sol::property(&R::height);
    ut["pos"] = sol::property(&R::pos);
    ut["size"] = sol::property(&R::size);
    ut["contains"] = &R::contains;
    ut["intersects"] = &R::intersects;
    ut[sol::meta_function::to_string] = [name](const R& r) { return fmt::format("{}({}, {}, {}, {})", name, r.left(), r.top(), r.width(), r.height()); };
}

void addColor(Lua& lua) {
    // A mistake gives magenta, which is easy to see.
    const auto wrong = [](lua_State* L, const std::string& message) {
        Lua::of(L).reportMistake(currentPlace(L).prefix() + message);
        return Color::MAGENTA;
    };
    // Everything that lua::to() takes for a color
    const auto from_value = [wrong](const sol::object& v) {
        const auto color_r = to<Color>(v);
        return color_r ? *color_r : wrong(v.lua_state(), color_r.error());
    };
    const auto from_numbers = [wrong](f32 r, f32 g, f32 b, sol::optional<f32> alpha, sol::this_state L) {
        const f32 a = alpha.value_or(1.0F);
        const auto [min, max] = std::ranges::minmax({r, g, b, a});
        return min >= 0.0F && max <= 1.0F ? Color{r, g, b, a}
                                          : wrong(L, fmt::format("expected numbers from 0 to 1 for a color, got ({}, {}, {}, {})", r, g, b, a));
    };

    auto ut = lua.newUsertype<Color>("Color", sol::call_constructor, sol::factories(from_value, from_numbers));
    ut["r"] = sol::readonly(&Color::r);
    ut["g"] = sol::readonly(&Color::g);
    ut["b"] = sol::readonly(&Color::b);
    ut["a"] = sol::readonly(&Color::a);
    ut["with_a"] = &Color::withA;
    ut["lighten"] = &Color::lighten;
    ut["mix"] = [](const Color& a, const Color& b, f32 factor) { return Color::mix(a, b, factor); };
    ut["to_linear"] = &Color::toLinear;
    ut["to_srgb"] = &Color::toSRGB;
    ut["to_hsv"] = [](const Color& c) {
        const auto hsv = c.toHSV();
        return std::tuple{hsv.x, hsv.y, hsv.z};
    };
    ut["from_hsv"] = [](f32 h, f32 s, f32 v) { return Color::fromHSVA({h, s, v, 1.0F}); };
    ut["random"] = [](sol::this_state L) {
        auto& rng = Lua::of(L).rng();
        const f32 r = rng.rngf();
        const f32 g = rng.rngf();
        return Color{r, g, rng.rngf()};
    };
    ut[sol::meta_function::equal_to] = [](const Color& a, const Color& b) { return static_cast<const vec4f&>(a) == static_cast<const vec4f&>(b); };
    ut[sol::meta_function::to_string] = [](const Color& c) { return fmt::format("Color({}, {}, {}, {})", c.r, c.g, c.b, c.a); };
}

void addStopwatch(Lua& lua) {
    auto ut = lua.newUsertype<Stopwatch>("Stopwatch", sol::call_constructor, sol::constructors<Stopwatch()>());
    ut["reset"] = &Stopwatch::reset;
    ut["elapsed_sec"] = &Stopwatch::elapsedSec;
    ut["elapsed_ms"] = &Stopwatch::elapsedMSFloat;
}
}  // namespace

void addBindings(Lua& lua) {
    addVec<2, f32>(lua, "Vec2f");
    addVec<3, f32>(lua, "Vec3f");
    addVec<4, f32>(lua, "Vec4f");
    addVec<2, i32>(lua, "Vec2i");
    addVec<3, i32>(lua, "Vec3i");
    addVec<4, i32>(lua, "Vec4i");
    addRect<f32>(lua, "Rectf");
    addRect<i32>(lua, "Recti");
    addColor(lua);
    addStopwatch(lua);
    addCVars(lua);
    lua.getGlobal("string").as<sol::table>()["partial_match"] = &partialWordMatch;
}
}  // namespace mle::lua
