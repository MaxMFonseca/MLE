#include "MaterialLook.h"

#include <algorithm>
#include <bit>
#include <optional>
#include <set>
#include <span>
#include <utility>

#include "mle/core/FileName.h"
#include "mle/lua/TableReader.h"

namespace mle {
namespace {
/// The name of a picture, or false for none
struct PictureName {
    std::string name;

    static std::expected<PictureName, std::string> fromLua(const sol::object& v) {
        if (lua::typeOf(v) == sol::type::boolean && !v.as<bool>()) {
            return PictureName{};
        }
        return lua::to<FileName>(v).transform([](FileName name) { return PictureName{std::move(name.text)}; });
    }
};

/// A color, or { color, strength }
struct Light {
    vec3f color{0.0F};

    static std::expected<Light, std::string> fromLua(const sol::object& v) {
        const auto table = lua::typeOf(v) == sol::type::table ? v.as<sol::table>() : sol::table{};
        const auto first = table.valid() ? table.raw_get<sol::object>(1) : sol::object{};
        if (!first.valid() || lua::typeOf(first) == sol::type::number) {
            return lua::to<Color>(v).transform([](const Color& color) { return Light{vec3f{color.toLinear()}}; });
        }
        const auto color_r = lua::to<Color>(first);
        const auto strength_r = lua::to<f32>(table.raw_get<sol::object>(2));
        if (!color_r || !strength_r || *strength_r < 0.0F) {
            return std::unexpected(fmt::format("expected {{ color, strength }}: {}", !color_r      ? color_r.error()
                                                                                     : !strength_r ? strength_r.error()
                                                                                                   : "the strength is at least 0"));
        }
        return Light{vec3f{color_r->toLinear()} * *strength_r};
    }
};

/// Reads the value of a parameter, if there is one.
void readParameter(lua::TableReader& r, std::string_view key, const Surface::Parameter& parameter, std::span<u32> values, std::string& picture) {
    const auto read = [&]<typename T>(std::optional<T> value) {
        r.opt(key, value);
        if constexpr (std::is_same_v<T, PictureName>) {
            picture = value ? value->name : picture;
        } else if constexpr (std::is_same_v<T, Color>) {
            if (value) {
                std::ranges::copy(std::bit_cast<std::array<u32, 4>>(vec4f{value->toLinear()}), values.begin());
            }
        } else if (value) {
            std::ranges::copy(std::bit_cast<std::array<u32, sizeof(T) / sizeof(u32)>>(*value), values.begin());
        }
    };
    switch (parameter.type) {
        case Surface::Type::NUMBER:
            return read(std::optional<f32>{});
        case Surface::Type::VEC2:
            return read(std::optional<vec2f>{});
        case Surface::Type::VEC3:
            return read(std::optional<vec3f>{});
        case Surface::Type::VEC4:
            return read(std::optional<vec4f>{});
        case Surface::Type::COLOR:
            return read(std::optional<Color>{});
        case Surface::Type::PICTURE:
            return read(std::optional<PictureName>{});
    }
}

const std::set<std::string_view> WORDS{"from",     "surface",   "base_color",      "emission_map",       "normal", "orm",    "tint",       "emission",
                                       "metallic", "roughness", "normal_strength", "occlusion_strength", "alpha",  "cutoff", "both_sides", "thing_color"};
}  // namespace

void Surface::read(lua::TableReader& r) {
    struct Definition {
        Type type = Type::NUMBER;
        std::array<u32, 4> values{};
        std::string picture;

        void read(lua::TableReader& r) {
            r.req("type", type);
            readParameter(r, "default", {.name = {}, .type = type}, values, picture);
        }
    };
    FileName file;
    r.req("shader", file);
    shader = std::move(file.text);
    if (!shader.empty() && !shader.ends_with(".frag")) {
        r.fail("shader", fmt::format("expected a .frag, got \"{}\"", shader));
    }
    std::map<std::string, Definition> definitions;  // Lua has no order.
    r.opt("parameters", definitions);
    u32 count = 0;
    for (auto& [name, definition] : definitions) {
        if (WORDS.contains(name)) {
            r.fail("parameters", fmt::format("every material has \"{}\" already, so this parameter needs another name", name));
        }
        const auto& parameter = parameters.emplace_back(Parameter{.name = name, .type = definition.type, .first = count});
        count += parameter.size();
        if (count > MAX_VALUES) {
            r.fail("parameters", fmt::format("there is place for {} numbers, and these are more", MAX_VALUES));
            return;
        }
        std::ranges::copy(std::span{definition.values}.first(parameter.size()), values.begin() + parameter.first);
        pictures.at(parameter.first) = std::move(definition.picture);
    }
}

MaterialLook MaterialLook::of(const assets::Front& front, const cook::MaterialInfo& info) {
    const auto name_of = [&](u32 part) { return part != cook::NONE ? fmt::format("{}#{}", front.name, front.file.parts()[part].name) : std::string{}; };
    return {
        .base_color = info.base_color,
        .emission = info.emissive,
        .metallic = info.metallic,
        .roughness = info.roughness,
        .normal_strength = info.normal_scale,
        .occlusion_strength = info.occlusion_strength,
        .cutoff = info.alpha_cutoff,
        .pictures = {name_of(info.base_color_texture), name_of(info.emissive_texture), name_of(info.normal_texture), name_of(info.orm_texture)},
        .alpha = info.alpha,
        .both_sides = info.double_sided,
        .surface = nullptr,
    };
}

void MaterialLook::read(lua::TableReader& r) {
    // These two have been read before, because they decide about the rest.
    std::string text;
    r.opt("from", text);
    r.opt("surface", text);

    const auto read_picture = [&](std::string_view key, Picture which) {
        std::optional<PictureName> picture;
        r.opt(key, picture);
        pictures.at(which) = picture ? std::move(picture->name) : pictures.at(which);
    };
    read_picture("base_color", BASE_COLOR);
    read_picture("emission_map", EMISSION);
    read_picture("normal", NORMAL);
    read_picture("orm", ORM);
    std::optional<Color> tint;
    r.opt("tint", tint);
    base_color = tint ? vec4f{tint->toLinear()} : base_color;
    std::optional<Light> light;
    r.opt("emission", light);
    emission = light ? light->color : emission;
    constexpr lua::Limits SHARE{.min = 0, .max = 1};
    r.opt("metallic", metallic, SHARE);
    r.opt("roughness", roughness, SHARE);
    r.opt("normal_strength", normal_strength, {.min = 0});
    r.opt("occlusion_strength", occlusion_strength, SHARE);
    r.opt("alpha", alpha);
    r.opt("cutoff", cutoff, SHARE);
    r.opt("both_sides", both_sides);
    r.opt("thing_color", thing_color, {.min = 0, .max = 4});
    if (surface) {
        for (const auto& parameter : surface->parameters) {
            readParameter(r, parameter.name, parameter, std::span{values}.subspan(parameter.first, parameter.size()), surface_pictures.at(parameter.first));
        }
    }
}
}  // namespace mle
