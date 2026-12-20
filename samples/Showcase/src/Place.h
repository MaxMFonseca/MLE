#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Ride.h"
#include "mle/cook/File.h"
#include "mle/core/FileName.h"
#include "mle/game/Crowd.h"
#include "mle/game/Paths.h"
#include "mle/lua/TableReader.h"
#include "mle/utils/Color.h"

namespace showcase {
/// The scenes, in the order of the menu and of the keys 1, 2, ... Each has a file in res/scenes.
enum class SceneId : u8 { THRONE, GRAVEYARD, ISLAND, CAVE, SWARM };
constexpr std::array SCENES{SceneId::THRONE, SceneId::GRAVEYARD, SceneId::ISLAND, SceneId::CAVE, SceneId::SWARM};
/// The pages of the panel, see topics.lua
enum class Topic : u8 { SUN, FOG, PICTURE, CAMERA, SOUND, UI, FIRES, FEAST, DEAD, NIGHT, LAND, VILLAGE, CRYSTALS, SWARM };

/// All that a file in res/scenes says about a scene
struct Place {
    /// What a topic changes about a thing. The HOST is somebody who gives a toast when he is asked, the BELL can be rung, and somebody lies in a GRAVE.
    /// People live in a HOME, and other HOUSES have light in the evening too. CRYSTALS and MUSHROOMS are the light of a cave, and the HEART takes and gives it.
    enum class Role : u8 { NOTHING, OUTLINED, HOST, BELL, GRAVE, HOME, HOUSE, MILL, LIGHTHOUSE, CRYSTAL, MUSHROOM, HEART };

    struct Thing {
        FileName model;
        std::vector<f32> at;
        f32 turns = 0.0F;  ///< Quarters to the left
        f32 size = 1.0F;
        f32 radius = 0.0F;    ///< Nobody walks through it.
        f32 wall = 0.0F;      ///< The same, for a line of this length
        std::vector<vec3f> bodies{};  ///< The same, for other round parts of it: x and y as seen from its middle, and the radius
        f32 plot = 0.0F;              ///< So far around it the land is flat, see Land.
        bool floats = false;          ///< at[2] is above the sea, and not above the land.
        f32 fire = 0.0F;      ///< How large the flames are in its sockets `flame`, `flame_1`, `flame_2`, ...
        f32 power = 0.0F;     ///< The light of all of them together. 0: what flames of this size give
        bool shadow = true;   ///< Its light throws shadows.
        bool hollow = false;  ///< Its light only comes out through its holes.
        bool embers = false;  ///< They rise from its fire.
        bool small = false;
        bool ground = false;
        bool only_shadow = false;  ///< Nobody sees it, like a roof.
        Role role = Role::NOTHING;
        Color tint = Color::WHITE;                ///< Of its light, for CRYSTALS and MUSHROOMS
        FileName clip{};                          ///< What somebody with a skeleton does
        FileName toast{};                         ///< And what he does while the host gives a toast
        std::map<std::string, FileName> holds{};  ///< Models in his sockets

        void read(lua::TableReader& r);
        [[nodiscard]] vec2f pos() const { return {at[0], at[1]}; }
        [[nodiscard]] cook::Transform place() const;
    };
    /// Something to walk up to. Steps lead to it from the side of -y, and nobody gets up at the other ones.
    struct Podium {
        vec2f center{};
        vec2f size{};
        f32 height = 0.0F;
        f32 steps = 1.0F;  ///< How deep all of them together are, in meters

        void read(lua::TableReader& r);
    };

    /// Hills, instead of flat ground, see Land. As many heights in x as in y, row by row, x first. The middle is at (0, 0).
    struct Hills {
        f32 cell = 0.5F;  ///< From one to the next, in meters
        std::vector<f32> heights;
        std::vector<vec4f> ways;  ///< Where people walk a lot, from (x, y) to (z, w)
        f32 way_width = 1.2F;

        void read(lua::TableReader& r);
    };

    vec2f start{};              ///< Of the player
    f32 turns = 0.0F;           ///< Quarters to the left, from looking to -y
    vec2f heights{0.0F, 4.0F};  ///< The lowest and the highest z of everything
    vec2f middle{};             ///< Small lamps fly around it, so far away at most.
    vec2f reach{5.0F, 3.7F};
    Ride opening;  ///< Before the player gets the camera
    Ride menu;     ///< Behind the menu
    Ride tour;
    std::vector<Topic> topics;  ///< Of the panel, after those that all scenes have
    std::vector<Podium> podiums;
    std::vector<Thing> things;
    Hills hills;
    std::vector<vec2f> spots;                   ///< Where people of a village like to stand
    std::vector<vec3f> perches;                 ///< For crows
    FileName carries{};                         ///< A lantern for the player
    std::map<std::string, std::string> values;  ///< What the settings of the panel are here, by their names

    void read(lua::TableReader& r);
    /// Of the ground, where somebody stands
    [[nodiscard]] f32 heightAt(vec2f pos) const;
    [[nodiscard]] std::vector<Wall> walls() const;
    /// Of the things that stand in the way
    [[nodiscard]] std::vector<CircleBody> obstacles() const;
    /// The ways around them, in a part of the place
    [[nodiscard]] PathGrid paths(vec2f center, vec2f size) const;
};
}  // namespace showcase
