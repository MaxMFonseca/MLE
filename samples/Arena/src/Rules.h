#pragma once

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "mle/assets/Assets.h"
#include "mle/lua/TableReader.h"

namespace arena {
using namespace mle;

/// The player or one kind of enemy. rules.lua says what the numbers mean.
struct Kind {
    ModelHnd model;
    std::optional<ModelHnd> weapon;
    std::map<std::string, ClipHnd> clips;
    f32 radius = 0.4F;
    f32 weight = 1.0F;
    f32 health = 1.0F;
    f32 speed = 1.0F;
    f32 feet = 1.0F;
    f32 damage = 1.0F;
    f32 reach = 1.0F;
    f32 attack_speed = 1.0F;
    f32 attack_pause = 0.3F;
    u32 wave = 1;
    f32 share = 1.0F;

    void read(lua::TableReader& r) {
        r.req("model", model);
        r.opt("weapon", weapon);
        r.req("clips", clips);
        for (const char* name : {"idle", "run", "attack", "death"}) {
            if (!clips.contains(name)) {
                r.fail("clips", fmt::format("{} is missing", name));
            }
        }
        r.opt("radius", radius, {.min = 0.1, .max = 2});
        r.opt("weight", weight, {.min = 0.01});
        r.req("health", health, {.min = 1});
        r.req("speed", speed, {.min = 0});
        r.opt("feet", feet, {.min = 0.1});
        r.req("damage", damage, {.min = 0});
        r.req("reach", reach, {.min = 0});
        r.opt("attack_speed", attack_speed, {.min = 0.1});
        r.opt("attack_pause", attack_pause, {.min = 0});
        r.opt("wave", wave, {.min = 1});
        r.opt("share", share, {.min = 0});
    }
};

struct Waves {
    u32 first = 3;
    u32 more = 2;
    u32 most = 14;
    f32 pause = 2.5F;
    f32 heal = 20.0F;

    void read(lua::TableReader& r) {
        r.opt("first", first, {.min = 1});
        r.opt("more", more);
        r.opt("most", most, {.min = 1, .max = 200});
        r.opt("pause", pause, {.min = 0});
        r.opt("heal", heal, {.min = 0});
    }
};

struct Rules {
    Kind player;
    std::vector<Kind> enemies;
    Waves waves;

    void read(lua::TableReader& r) {
        r.req("player", player);
        r.req("enemies", enemies);
        if (std::ranges::none_of(enemies, [](const Kind& kind) { return kind.wave == 1 && kind.share > 0.0F; })) {
            r.fail("enemies", "one of them has to come in wave 1");
        }
        r.opt("waves", waves);
    }
};
}  // namespace arena
