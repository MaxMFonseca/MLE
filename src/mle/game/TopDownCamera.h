#pragma once

#include <optional>

#include "mle/math/Camera.h"
#include "mle/math/Heightfield.h"
#include "mle/math/Types2D.h"
#include "mle/utils/Types.h"

namespace mle {
/// A camera for games that are seen from above. The game says what happens, and this makes a smooth movement out of it, the same at every
/// frame rate. It does not know any input.
///
/// view_.follow(player.pos);
/// view_.turn(mouse.x * 0.004F, -mouse.y * 0.004F);  // As if the hand holds the ground
/// view_.update(dt, &ground_);
///
/// const Ray3f ray = view_.camera().ray(cursor, screen);
/// if (const auto distance = ground_.raycast(ray)) { aimAt(ray.at(*distance)); }
///
/// Plain data without a thread of its own. Numbers that make no sense are left out, and the log says so.
class TopDownCamera final {
  public:
    struct CreateInfo {
        // Angles are in radians, distances in units of the world, times in seconds.
        f32 yaw = 0.0F;        ///< 0 looks along y, more turns to the left.
        f32 pitch = 1.1F;      ///< 0 looks along the ground, half a pi straight down.
        f32 distance = 20.0F;  ///< From the point it looks at.
        vec2f pitch_range{0.7F, 1.5F};
        vec2f distance_range{8.0F, 40.0F};
        f32 fov = 0.75F;
        f32 follow_half_life = 0.08F;  ///< Every such time halves the way that is left to the thing it follows.
        f32 turn_half_life = 0.04F;    ///< The same for turn() and zoom().
        f32 push_half_life = 0.08F;    ///< The same for the way back after a push().
        f32 look_ahead = 4.0F;         ///< How far lookAhead() can move it.
        f32 shake_size = 0.6F;         ///< How far the strongest shake moves it in x and in y.
        f32 shake_time = 0.6F;         ///< How long that takes to end.
        f32 above_ground = 1.0F;       ///< How far it stays above the ground.
        u64 seed = 0;                  ///< For the shaking.
        /// The point it looks at stays in here, except while it is pushed or shaken.
        std::optional<Rectf> limits{};
    };
    using CI = CreateInfo;

    TopDownCamera() :
        TopDownCamera(CI{}) {}
    explicit TopDownCamera(const CI& ci);

    /// The point to look at. Call it before every update: from one to the next this counts as a movement in a straight line.
    void follow(vec3f pos);
    /// Adds to the angles: to the left, and down.
    void turn(f32 yaw, f32 pitch = 0.0F);
    /// Adds to the distance.
    void zoom(f32 distance);
    /// Shows more of what is in this direction on the screen: x to the right and y down, with a length up to 1. For a cursor it is
    /// cursor / screen * 2 - 1. Stays until the next call.
    void lookAhead(vec2f direction);
    /// Moves the picture at once and lets it come back, for a hit or the kick of a weapon. In x and y of the world.
    void push(vec2f way);
    /// From 0 to 1. Adds up, but never above 1.
    void shake(f32 strength);
    /// It goes there smoothly.
    void setLimits(const std::optional<Rectf>& limits) { ci_.limits = limits; }

    /// The next update goes to the end of all movement at once, for a teleport or a new map. The first one always does.
    void jump() {
        jump_ = true;
        push_ = {};
        shake_ = 0.0F;
    }
    /// Once per frame or simulation step, after follow().
    void update(f32 dt, const Heightfield* ground = nullptr);

    [[nodiscard]] const Camera& camera() const { return camera_; }
    /// Where turn() has brought it, also while it is still on the way. The keys of the player are turned by this to walk as the picture shows it.
    [[nodiscard]] f32 yaw() const { return angles_.target.x; }
    /// Where zoom() has brought it. A game can save it for the next start.
    [[nodiscard]] f32 distance() const { return angles_.target.z; }

  private:
    /// Runs after a target.
    struct Runner {
        vec3f target{0.0F};  // Now
        vec3f last{0.0F};    // At the last update
        vec3f behind{0.0F};  // Way from there to the value. Small numbers, so nothing gets lost far away from 0.

        void run(f32 dt, f32 half_life);
        [[nodiscard]] vec3f value() const { return last + behind; }
    };

  private:
    CI ci_;
    Runner angles_;  // Yaw, pitch and distance
    Runner point_;   // The point it looks at
    vec3f follow_{0.0F};
    vec2f ahead_{0.0F};
    vec2f push_{0.0F};
    f32 shake_ = 0.0F;
    f64 shaken_ = 0.0;  // Seconds that it has shaken so far
    bool jump_ = true;
    Camera camera_;
};
}  // namespace mle
