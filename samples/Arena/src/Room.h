#pragma once

#include <vector>

#include "mle/assets/Assets.h"
#include "mle/game/Crowd.h"
#include "mle/lua/TableReader.h"
#include "mle/scene/Scene.h"

namespace arena {
using namespace mle;

/// What stands in the room, see room.lua.
struct Room {
    struct Thing {
        ModelHnd model;
        std::vector<f32> at;
        f32 turns = 0.0F;
        f32 radius = 0.0F;
        f32 fire = 0.0F;
        bool small = false;
        bool ground = false;

        void read(lua::TableReader& r);
        [[nodiscard]] vec2f pos() const { return {at[0], at[1]}; }
        [[nodiscard]] cook::Transform place() const;
    };

    vec2f size{1.0F};
    std::vector<Thing> things;

    void read(lua::TableReader& r);
    [[nodiscard]] std::vector<Wall> walls(u32 layers) const;
    /// Everything that does not move, and the fires at this second of the game
    void show(SceneView& view, const ModelHnd& flame, f64 seconds) const;
};
}  // namespace arena
