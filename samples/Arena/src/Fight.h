#pragma once

#include <span>
#include <vector>

#include "Room.h"
#include "Rules.h"
#include "mle/scene/Anim.h"
#include "mle/scene/Moving.h"
#include "mle/utils/RNG.h"
#include "mle/utils/Utils.h"

namespace arena {
/// What the player wants in this step.
struct Order {
    vec2f move{0.0F};  ///< Not longer than 1
    vec2f aim{0.0F};   ///< The place that the player looks at
    bool attack = false;
    bool dash = false;
};

struct Fighter {
    enum class State : u8 { SPAWNING, FREE, ATTACKING, STRUCK, DASHING, DEAD };

    const Kind* kind = nullptr;
    u64 id = 0;
    State state = State::FREE;
    f32 seconds = 0.0F;  ///< In this state
    f32 health = 0.0F;
    f32 pause = 0.0F;  ///< Seconds until it can attack again
    vec2f pos{0.0F};
    vec2f walk{0.0F};   ///< Meters in a second that it wants to go in this step
    vec2f knock{0.0F};  ///< And those that something pushes it with
    f32 angle = 0.0F;   ///< 0 looks along -y, more turns to the left.
    u32 attacks = 0;
    f32 side = 1.0F;    ///< Around what stands in the way: 1 on the left, -1 on the right
    f32 detour = 0.0F;  ///< Seconds until it can choose another one
    f32 stuck = 0.0F;   ///< Seconds that it has not got on
    Moving<cook::Transform> place{};
    AnimPlayer anim{};

    [[nodiscard]] bool alive() const { return state != State::DEAD; }
    [[nodiscard]] vec2f front() const;
    /// A clip that it does not have changes nothing.
    bool play(const std::string& clip, const AnimPlay& how = {});
    void become(State next);
};

/// The rules of the game, without a picture and without keys. The same seed and the same orders give the same fight.
class Fight final {
  public:
    MLE_NO_COPY_MOVE(Fight)
    static constexpr f32 DASH_PAUSE = 0.9F;

    /// It has its own rules and its own room, so the files can change while it goes on.
    Fight(Rules rules, Room room, u64 seed);
    ~Fight() = default;

    void step(const Order& order);

    [[nodiscard]] const Fighter& player() const { return player_; }
    [[nodiscard]] std::span<const Fighter> enemies() const { return enemies_; }  ///< The dead ones lie there for a while.
    [[nodiscard]] u32 wave() const { return wave_; }
    [[nodiscard]] u32 kills() const { return kills_; }
    [[nodiscard]] u32 left() const;  ///< Enemies of this wave
    [[nodiscard]] f32 dashPause() const { return dash_pause_; }
    /// What the camera should feel of this step, from 0 to 1
    [[nodiscard]] f32 shake() const { return shake_; }

  private:
    void nextWave();
    void spawn();
    void command(const Order& order);
    void think(Fighter& enemy);
    /// Everybody goes as far as there is room.
    void walk();
    void animate(Fighter& who);
    /// The moment in which the weapon is there
    void strike(Fighter& by);
    void hurt(Fighter& who, const Fighter& by);
    [[nodiscard]] vec2f wayAround(Fighter& who, vec2f target) const;

  private:
    const Rules rules_;  // Every fighter points to its kind in here.
    const Room room_;
    std::vector<Wall> walls_;
    RNG rng_;
    Fighter player_;
    std::vector<Fighter> enemies_;
    std::vector<CircleBody> bodies_;
    vec2f dash_{0.0F};
    f32 dash_pause_ = 0.0F;
    f32 wants_dash_ = 0.0F;  // For so many seconds the last press counts.
    f32 wants_attack_ = 0.0F;
    u64 last_id_ = 1;
    u32 wave_ = 0;
    u32 to_come_ = 0;
    f32 wait_ = 0.0F;  // Until the next wave or the next one of a wave
    u32 kills_ = 0;
    f32 shake_ = 0.0F;
};
}  // namespace arena
