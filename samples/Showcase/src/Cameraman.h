#pragma once

#include <array>
#include <optional>

#include "Params.h"
#include "Ride.h"
#include "mle/game/TopDownCamera.h"
#include "mle/scene/Moving.h"

namespace showcase {
/// Shows the scene in three ways: from above the player, on a ride, or as somebody flies it. From one to the next it glides.
class Cameraman final {
  public:
    enum class Kind : u8 { FOLLOW, RIDE, FREE };

    /// What it follows, in each step and in every way that it shows the scene, so it is there when somebody wants it. `ahead` is like in
    /// TopDownCamera::lookAhead().
    void step(f32 dt, vec3f focus, vec2f ahead, Params::Camera& params, const Heightfield* land = nullptr);
    /// For each picture. Rides and flights go on also while the game stands still.
    void update(f32 dt);

    /// A glide takes so many seconds. The first picture comes without one.
    void follow(f32 glide);
    /// Then it follows the player, if it does not loop and `then_follows` says so.
    void ride(const Ride& ride, f32 glide, bool then_follows);
    /// From where it is now
    void fly();
    /// In the air: to the right, forward and up in meters, then angles to the left and down, and degrees of the field of view
    void move(vec3f way, vec2f look, f32 zoom);

    void shake() { above_.shake(1.0F); }
    void push(vec2f way) { above_.push(way); }

    [[nodiscard]] Kind kind() const { return kind_; }
    /// A ride that does not loop has come to its end.
    [[nodiscard]] bool done() const { return kind_ == Kind::RIDE && !ride_.loops && second_ >= ride_.seconds; }
    [[nodiscard]] const Moving<Camera>& camera() const { return shown_; }

  private:
    void begin(Kind kind, f32 glide);
    [[nodiscard]] Camera flying() const;

  private:
    Kind kind_ = Kind::FOLLOW;
    Moving<Camera> shown_{};
    bool has_shown_ = false;

    TopDownCamera above_;
    std::optional<std::array<f32, 7>> numbers_;  // That above_ was made with
    Moving<Camera> following_{};

    Ride ride_;
    f32 second_ = 0.0F;
    bool then_follows_ = false;

    vec3f pos_{};     // Of the flight
    vec2f angles_{};  // To the left from looking along y, and down
    f32 fov_ = 41.0F;
    Camera smooth_{};

    Camera from_{};  // Where a glide has begun
    f32 glide_ = 0.0F;
    f32 glided_ = 0.0F;
};
}  // namespace showcase
