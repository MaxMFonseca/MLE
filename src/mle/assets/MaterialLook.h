#pragma once

#include <array>
#include <expected>
#include <memory>
#include <sol/forward.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "Front.h"
#include "mle/math/Types2D.h"

namespace mle {
namespace lua {
class TableReader;
}

/// A shader of the game with parameters of its own, from a file like surfaces/wisp.lua. See mle/materials/standard.lua.
struct Surface {
    static constexpr usize MAX_VALUES = 12;

    enum class Type : u8 { NUMBER, VEC2, VEC3, VEC4, COLOR, PICTURE };
    struct Parameter {
        std::string name;
        Type type = Type::NUMBER;
        u32 first = 0;  ///< In MaterialData::surface

        [[nodiscard]] u32 size() const { return type < Type::COLOR ? std::to_underlying(type) + 1U : type == Type::COLOR ? 4U : 1U; }
        bool operator==(const Parameter&) const = default;
    };

    std::string name;                                ///< "surfaces/wisp"
    std::string shader;                              ///< "surfaces/wisp.frag"
    std::vector<Parameter> parameters;               ///< Sorted by name
    std::array<u32, MAX_VALUES> values{};            ///< Of a material that says nothing. A color is linear, and a picture is not in here.
    std::array<std::string, MAX_VALUES> pictures{};  ///< The names of the pictures, at the same places

    bool operator==(const Surface&) const = default;
    void read(lua::TableReader& r);
};

/// All that a material says, with what it has from others.
struct MaterialLook {
    using Alpha = cook::MaterialInfo::Alpha;
    enum Picture : u8 { BASE_COLOR, EMISSION, NORMAL, ORM, PICTURES };

    // What a shader sees, see MaterialData. Colors are linear.
    vec4f base_color{1.0F};
    vec3f emission{0.0F};
    f32 metallic = 0.0F;
    f32 roughness = 1.0F;
    f32 normal_strength = 1.0F;
    f32 occlusion_strength = 1.0F;
    f32 cutoff = 0.5F;                             ///< For Alpha::MASK
    u32 thing_color = 0;                           ///< Which one of SceneModel::colors, from 1 on, or 0 for none
    std::array<std::string, PICTURES> pictures{};  ///< Their names, or nothing

    // These decide about the pipeline.
    Alpha alpha = Alpha::OPAQUE;
    bool both_sides = false;
    std::shared_ptr<const Surface> surface;  ///< Or null

    std::array<u32, Surface::MAX_VALUES> values{};  ///< For the surface
    std::array<std::string, Surface::MAX_VALUES> surface_pictures{};

    /// The material of a model
    [[nodiscard]] static MaterialLook of(const assets::Front& front, const cook::MaterialInfo& info);
    void read(lua::TableReader& r);
};
}  // namespace mle
