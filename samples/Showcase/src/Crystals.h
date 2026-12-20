#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "Heart.h"
#include "Lake.h"
#include "Params.h"
#include "Place.h"
#include "mle/effects/Effects.h"
#include "mle/game/Crowd.h"
#include "mle/math/Heightfield.h"
#include "mle/scene/Moving.h"
#include "mle/scene/Scene.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// All light of the cave comes from them. They ring when somebody touches them, and the others around answer. New ones grow, and all but the heart break.
class Crystals final {
  public:
    static constexpr usize MOST = 60;  ///< Of those that somebody has let grow. Then the oldest one breaks.

    /// The effects have to stay for as long as this.
    Crystals(const Place& place, const Heightfield& ground, Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const;
    /// False: there is no room for one.
    bool grow(vec2f at, const Heightfield& ground, vec2f player);
    /// The one that is closest to the ray. False: there is none.
    bool shatter(const Ray3f& ray);
    /// All around it answer, the later and the weaker the farther away they are.
    void ring(usize number, f32 strength);
    void step(f32 dt, vec2f player, f32 radius, const Heart& heart, Lake& lake, Params::Cave& params);
    void show(SceneView& view, Params::Cave& params) const;
    void addObstacles(std::vector<CircleBody>& bodies, f32 size) const;  ///< `size` is that of the panel.

    [[nodiscard]] usize count() const { return all_.size(); }
    [[nodiscard]] usize grown() const;

  private:
    struct Kind {
        ModelHnd model;
        f32 radius = 0.0F;  // On the ground
        f32 height = 0.0F;
    };
    struct One {
        usize kind = 0;
        vec3f pos{};
        f32 turn = 0.0F;
        f32 size = 1.0F;
        Color color{};
        bool is_heart = false;
        bool is_grown = false;
        bool is_touched = false;
        f32 age = 0.0F;                   // Seconds
        std::optional<f32> until_ring{};  // Seconds until it answers
        f32 rings_with = 0.0F;            // From 0 to 1
        f32 excited = 0.0F;               // More light for a while, from 0 to 1
        f32 more = 0.0F;                  // The same, but it doesn't start at once
        Moving<f32> grows{1.0F};          // Part of its size
        Moving<f32> light{};              // Part of its light
    };
    /// A piece of a broken one
    struct Shard {
        Moving<cook::Transform> place{};
        vec3f speed{};
        vec3f axis{};
        f32 spin = 0.0F;
        f32 floor = 0.0F;
        f32 left = 0.0F;  // Seconds
        Color color{};
    };
    [[nodiscard]] Color colorOf(const One& one, Params::Cave& params) const;
    [[nodiscard]] f32 radiusOf(const One& one, f32 size) const { return kinds_.at(one.kind).radius * one.size * size * one.grows.now; }
    void breakUp(usize number);
    void sound(const One& one, f32 strength) const;
    void stepShards(f32 dt);

  private:
    Effects* effects_;
    std::array<Kind, 5> kinds_;
    ModelHnd shard_;
    std::vector<One> all_;
    std::vector<Shard> shards_;
    RNG rng_{17};
    f64 seconds_ = 0.0;
    f32 size_ = 1.0F;  // Of the panel, in the last step
};
}  // namespace showcase
