#pragma once

#include <span>

#include "mle/math/Types.h"

namespace mle {
/// One of a crowd, for separate().
struct CircleBody {
    u64 id = 0;  ///< Different for everybody, so the order of the list does not matter.
    vec2f pos{};
    vec2f move{};  ///< Where it wants to go in this step.
    f32 radius = 0.5F;
    f32 weight = 1.0F;   ///< Light ones make room for heavy ones. Nobody pushes an infinite one.
    u32 layers = 1;      ///< Bits: what it is.
    u32 stops_at = ~0U;  ///< Bits: what is in its way. Two bodies only stop and push each other when both agree.
};

/// A line that nobody goes through. The sides of a room, or of a box in it.
struct Wall {
    vec2f from{};
    vec2f to{};
    u32 layers = ~0U;  ///< It stops who has one of these bits in stops_at.
};

/// One step of a crowd. Everybody goes as far as the others leave room, and those who are too close push each other apart.
/// Only `pos` changes, and nobody is pushed farther than the usual radius in one step.
///
/// bodies_.push_back({.id = id, .pos = pos, .move = velocity * dt, .radius = 0.4F, .layers = ENEMY});
/// separate(bodies_, walls);
///
/// The center of a body never gets to the other side of a wall, no matter how far it wants to go or how many push it.
/// The result is the same on every system, and for every order of the bodies. Any thread.
/// For steps, not for journeys: when 10,000 want to go 100 units at once, everybody can meet everybody, and that takes seconds and 500 MB.
/// And two that run towards each other can change places when both go more than half of the way between them.
void separate(std::span<CircleBody> bodies, std::span<const Wall> walls = {});

/// How much of a way, from 0 to 1, is free until the first wall with one of these layers. For projectiles, beams, and who can see whom.
[[nodiscard]] f32 freeWay(vec2f from, vec2f to, std::span<const Wall> walls, u32 layers = ~0U);
}  // namespace mle
