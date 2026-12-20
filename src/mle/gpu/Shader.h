#pragma once

#include <array>
#include <expected>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "Vulkan.h"

namespace mle {
/// Values for the constants of a shader, by their names: layout(constant_id = 0) const int QUALITY = 1;
using ShaderConstants = std::map<std::string, f64>;

/// A compiled shader, and what a pipeline has to know about it.
struct Shader {
    enum class Type : u8 { BOOL, INT, UINT, FLOAT };
    struct Constant {
        std::string name;
        u32 id = 0;
        Type type = Type::BOOL;
    };
    /// Of a work group in one direction
    struct Size {
        u32 value = 1;
        std::optional<u32> constant{};  ///< The id of the constant that can change it
    };

    std::vector<u32> code;
    // NOLINTNEXTLINE(bugprone-invalid-enum-default-initialization): not known yet
    vk::ShaderStageFlagBits stage{};
    u32 push_bytes = 0;       ///< Size of its push constants
    bool small_push = false;  ///< There are 8 or 16 bit types in them.
    u32 outputs = 0;          ///< Bit n: a fragment shader has a color with location n.
    std::vector<Constant> constants;
    std::array<Size, 3> group;

    /// Any file can be read, whatever is in it. Nothing: it is no compiled shader, or only a part of one.
    static std::optional<Shader> read(std::span<const u8> file);
};
}  // namespace mle
