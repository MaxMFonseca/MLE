#pragma once

#include <string>
#include <vector>

#include "Params.h"
#include "Place.h"
#include "mle/effects/Effects.h"
#include "mle/game/Paths.h"
#include "mle/scene/Anim.h"
#include "mle/scene/Moving.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// Those who lie in the graves of a place. When somebody wakes them, they climb out, run around everything to the ring in the middle, and dance there. Later
/// they go back and sink into the earth.
class Dead final {
  public:
    /// The effects have to stay for as long as this.
    Dead(const Place& place, Effects& effects);

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// The sound that wakes them, or sends them back, comes from here. Those who are close hear it first.
    void call(vec2f from);
    /// Nobody goes through the player.
    void step(f32 dt, const CircleBody& player, Params::Dead& params);
    void show(SceneView& view, Params::Dead& params) const;

    /// They have been called to come.
    [[nodiscard]] bool awake() const { return is_awake_; }
    [[nodiscard]] usize graves() const { return all_.size(); }
    /// So many are not in their graves.
    [[nodiscard]] usize up() const;
    [[nodiscard]] usize dancing() const;

  private:
    enum class Does : u8 { SLEEPS, RISES, COMES, DANCES, LEAVES, SINKS };
    struct One {
        vec2f grave{};
        f32 grave_angle = 0.0F;
        bool is_called = false;  // He wants to dance.
        f32 until_hears = 0.0F;  // Seconds
        Does does = Does::SLEEPS;
        f32 since = 0.0F;  // Seconds
        vec2f pos{};
        vec2f move{};
        f32 depth = 0.0F;  // Under the ground
        f32 angle = 0.0F;
        f32 on_ring = 0.0F;  // Radians, where he is in the ring
        std::vector<vec2f> way{};
        usize corner = 0;  // Of the way, the next one
        Moving<cook::Transform> place{};
        AnimPlayer anim{};
    };

    void begin(One& one, Does does);
    void stepOne(f32 dt, usize number, One& one, f32 speed);
    /// Goes along his way. True: he is at its end.
    bool walk(f32 dt, One& one, f32 speed);
    void dance(f32 dt, usize number, One& one, f32 speed);
    void turnTo(f32 dt, One& one, f32 angle);
    void push(const CircleBody& player);

  private:
    Effects* effects_;
    vec2f middle_;
    std::vector<Wall> walls_;
    std::vector<CircleBody> obstacles_;
    PathGrid paths_;
    ModelHnd model_;
    ModelHnd lantern_;
    ClipHnd rise_;
    ClipHnd idle_;
    ClipHnd run_;
    ClipHnd walk_;
    ClipHnd dance_;
    std::vector<One> all_;
    std::vector<CircleBody> bodies_;
    bool is_awake_ = false;
    usize wanted_ = 0;     // So many of them may get up.
    f32 ring_ = 0.0F;      // Radians that it has turned
    f64 rounds_ = 0.0;     // So often they have danced it from the start to the end.
    bool begins_ = false;  // They do it again in this step.
};
}  // namespace showcase
