#pragma once

#include <expected>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "File.h"

namespace mle::lua {
class TableReader;
}

namespace mle::cook {
/// What a picture is for
enum class TextureUse : u8 {
    COLOR,
    NORMAL,  ///< A normal map with y up, as in glTF
    DATA,    ///< Numbers that are no colors, like a height or a roughness
    MASK,    ///< Only the red channel, as numbers
};

/// What cook() does with a file
struct Options {
    u32 triangles = max<u32>();               ///< At most, in the finest level of detail of a mesh
    u32 lods = MeshInfo::MAX_LODS;            ///< Levels of detail of a mesh
    u32 max_texture = TextureInfo::MAX_SIZE;  ///< The longer side of a picture
    bool mips = true;
    bool compressed = true;
    // Only for picture files. In a model, the materials say what a picture is for, and nothing is premultiplied.
    TextureUse use = TextureUse::COLOR;
    bool premultiplied = true;  ///< Colors are multiplied with their alpha, for UI, particles and decals.

    void fields(this auto& self, auto& archive) {
        archive(self.triangles, self.lods, self.max_texture, self.mips, self.compressed, self.use, self.premultiplied);
    }
};

/// What cook.lua can say about files, and a file next to a source about this one: some of the Options, by their names. Only `compressed` is
/// written as format = "compressed" or "rgba8".
struct Settings {
    std::optional<u32> triangles;
    std::optional<u32> lods;
    std::optional<u32> max_texture;
    std::optional<bool> mips;
    std::optional<bool> compressed;
    std::optional<TextureUse> use;
    std::optional<bool> premultiplied;

    void read(lua::TableReader& r);
    void applyTo(Options& options) const;
};

/// enemies/Pack1.glb.lua: settings for one file, and what the source itself cannot say
struct FileSettings : Settings {
    struct Event {
        f32 time = 0.0F;
        std::string name;

        void read(lua::TableReader& r);
    };
    struct Clip {
        bool loop = true;
        std::vector<Event> events;

        void read(lua::TableReader& r);
    };
    /// All numbers are in the axes of the file, so y is up.
    struct Socket {
        std::string joint;  ///< Without one it belongs to the whole model, like the tip of a sword.
        vec3f position{0.0F};
        vec3f rotation{0.0F};  ///< Degrees around x, then y, then z, like XYZ Euler in Blender
        f32 scale = 1.0F;

        void read(lua::TableReader& r);
    };
    std::map<std::string, Clip> clips;
    std::map<std::string, Socket> sockets;
    std::map<std::string, std::string> materials;  ///< For a material of the file: a Lua file that takes its place on the meshes, like "materials/witch_hair"

    void read(lua::TableReader& r);  // NOLINT(bugprone-derived-method-shadowing-base-method) It reads those of the base too.
    /// The file is for messages. The error has all mistakes with their lines.
    static std::expected<FileSettings, std::string> parse(const std::string& file, std::string_view code);
    /// A message about a value that does not fit to the source, with its line. The place is something like {"clips", "Walk"}.
    [[nodiscard]] std::string mistake(const std::vector<std::string>& place, std::string_view text) const;

  private:
    std::string file_;
    std::string code_;
};

/// The file cook.lua in the root of a folder with sources:
///
/// return {
///     { match = "enemies/**.glb", triangles = 4000, max_texture = 1024 },
///     { match = "ui/**.png", format = "rgba8", mips = false },
/// }
///
/// Each value comes from the first line that matches the file and has it. Every thread may use it at the same time.
class Rules final {
  public:
    /// The file is for messages. The error has all mistakes with their lines.
    static std::expected<Rules, std::string> parse(const std::string& file, std::string_view code);

    /// For a file, by its name in the tree
    [[nodiscard]] Options of(std::string_view name) const;
    /// A message for each line that matches none of these files
    [[nodiscard]] std::vector<std::string> unused(std::span<const std::string> names) const;

  private:
    struct Rule : Settings {
        std::string match;

        void read(lua::TableReader& r);  // NOLINT(bugprone-derived-method-shadowing-base-method) It reads those of the base too.
    };
    std::vector<Rule> rules_;
    std::string file_;
    std::string code_;
};

/// * is everything in the name of a file or folder, ** goes through folders too, and ? is one letter.
[[nodiscard]] bool matches(std::string_view pattern, std::string_view name);
}  // namespace mle::cook
