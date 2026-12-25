#pragma once

#include <string_view>

namespace mle {
/// All words that people type or see in the names of files and in Lua, so that each of them can be changed here.
struct Words {
    static constexpr std::string_view LUA = ".lua";
    static constexpr std::string_view PATCH = ".patch.lua";  ///< ui/Hud.patch.lua changes what ui/Hud.lua has made.

    // For the cooker, see mle/cook. bow.glb.lua has the settings for bow.glb.
    static constexpr std::string_view COOKED = ".cooked";
    static constexpr std::string_view COOK_RULES = "cook.lua";
    static constexpr std::string_view SHARED = "shared/";  ///< A folder with the pictures of all models in a folder of cooked files

    // Names of layers. cmake/MLEResources.cmake writes the first three into the layers.txt next to a program.
    static constexpr std::string_view ENGINE = "mle";
    static constexpr std::string_view GAME = "game";
    static constexpr std::string_view DLC = "dlc/";
    static constexpr std::string_view MODS = "mods/";
    static constexpr std::string_view LAYERS_FILE = "layers.txt";

    static constexpr std::string_view MOD_FILE = "mod.txt";  ///< It makes a folder or a zip file a mod.
    static constexpr std::string_view RUNNING_MOD_FILE = "running_mod.txt";

    static constexpr std::string_view DATA = "Data";         ///< What a file writes its content into: Data.weapon.bow = { ... }
    static constexpr std::string_view DATA_MODULE = "data";  ///< The module that has the content of all files.
    static constexpr std::string_view REQUIRE_ALL = "require_all";
};
}  // namespace mle
