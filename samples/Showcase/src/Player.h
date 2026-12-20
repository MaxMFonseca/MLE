#pragma once

#include <span>
#include <string>
#include <vector>

#include "Place.h"
#include "mle/effects/Effects.h"
#include "mle/game/Crowd.h"
#include "mle/math/Heightfield.h"
#include "mle/scene/Anim.h"
#include "mle/scene/Scene.h"

namespace showcase {
using namespace mle;

/// Somebody who walks and dashes. He goes where step() says, and not through walls.
class Player final {
  public:
    static constexpr f32 RADIUS = 0.45F;

    /// The effects have to stay for as long as the player.
    explicit Player(Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const;
    /// At once
    void put(vec2f pos, f32 angle, f32 height = 0.0F);
    /// What he stands on, and what is in his way
    struct Ground {
        const Place& place;
        const Heightfield* land = nullptr;  ///< Instead of that of the place. The sea is at z = 0 there, and he does not go where it is deep.
        std::span<const Wall> walls;
        std::span<const CircleBody> obstacles;
    };
    /// `way` is where he wants to go, not longer than 1.
    void step(f32 dt, vec2f way, bool dashes, const Ground& ground);
    void show(SceneView& view) const;
    /// A lantern, or nothing
    void carry(ModelHnd lantern) { lantern_ = std::move(lantern); }

    [[nodiscard]] vec2f pos() const { return pos_; }
    /// Of the ground under him
    [[nodiscard]] f32 height() const { return height_; }
    [[nodiscard]] f32 angle() const { return angle_; }
    [[nodiscard]] const Moving<cook::Transform>& place() const { return place_; }

  private:
    [[nodiscard]] cook::Transform now() const;
    void animate(f32 dt, f32 speed, bool dashes);
    /// Not into deep water, but along the beach or out of it
    [[nodiscard]] vec2f dryWay(const Heightfield& land, vec2f to) const;

  private:
    Effects* effects_;
    ModelHnd model_;
    ModelHnd lantern_{};
    ClipHnd idle_;
    ClipHnd run_;
    ClipHnd dash_;
    vec2f pos_{0.0F};
    f32 height_ = 0.0F;  // Of the ground under him
    f32 angle_ = 0.0F;
    f32 dash_left_ = 0.0F;  // Seconds
    Moving<cook::Transform> place_{};
    AnimPlayer anim_{};
    EffectHnd dust_{};
    std::vector<CircleBody> bodies_;
};
}  // namespace showcase
