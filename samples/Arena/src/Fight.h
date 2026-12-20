#pragma once

#include <map>
#include <span>
#include <utility>
#include <vector>

#include "Room.h"
#include "Rules.h"
#include "mle/game/Paths.h"
#include "mle/utils/Archive.h"
#include "mle/utils/RNG.h"
#include "mle/utils/Utils.h"

namespace arena {
/// What a player wants in this step.
struct Order {
    vec2f move{0.0F};  ///< Not longer than 1
    vec2f aim{0.0F};   ///< The place that the player looks at
    bool attack = false;
    bool dash = false;

    /// See InputQueue.
    void merge(const Order& earlier) {
        attack = attack || earlier.attack;
        dash = dash || earlier.dash;
    }
    void fields(this auto& self, auto& archive) { archive(self.move, self.aim, self.attack, self.dash); }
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
    Act act = Act::IDLE;
    u32 acts = 0;          ///< Another number: the act begins again.
    f32 act_speed = 1.0F;  ///< Of its clip
    Act legs = Act::IDLE;  ///< What the feet of a player do in a blow
    f32 legs_speed = 1.0F;
    u8 hurts = 0;  ///< Another number: something has hurt it.

    [[nodiscard]] bool alive() const { return state != State::DEAD; }
    [[nodiscard]] vec2f front() const;
    /// How far a dead one is in the ground already
    [[nodiscard]] f32 sunk() const;
    void become(State next);
    void begin(Act next, f32 speed = 1.0F);
    /// The same one goes on.
    void keep(Act next, f32 speed = 1.0F);

    /// Without the kind, because the other side has its own rules.
    void fields(this auto& self, auto& archive) {
        archive(self.id, atMost(self.state, State::DEAD), self.seconds, self.health, self.pause, self.pos, self.walk, self.knock, self.angle, self.attacks,
                atMost(self.act, Act::DEATH), self.acts, self.act_speed, atMost(self.legs, Act::DEATH), self.legs_speed, self.hurts);
    }
};

using Enemy = Fighter;

struct Player : Fighter {
    static constexpr f32 DASH_PAUSE = 0.9F;

    u8 number = 0;  ///< The lowest one that nobody else has. Each has a color of its own.
    vec2f dash{0.0F};
    f32 dash_pause = 0.0F;
    f32 wants_dash = 0.0F;  ///< For so many seconds the last press counts.
    f32 wants_attack = 0.0F;

    void fields(this auto& self, auto& archive) {
        self.Fighter::fields(archive);
        archive(self.number, self.dash, self.dash_pause, self.wants_dash, self.wants_attack);
    }
};

/// What stands in the room, for those who walk
class Ground final {
  public:
    explicit Ground(const Room& room);

    /// One step of a player who is alone there: all that a client knows at once. The others and the blows come from the server.
    void step(Player& player, const Order& order) const;

  private:
    friend class Fight;

    std::vector<CircleBody> things_;
    std::vector<Wall> walls_;
};

/// The rules of the game, without a picture, without keys and without a network. The same seed and the same orders give the same fight.
class Fight final {
  public:
    MLE_NO_COPY_MOVE(Fight)

    /// It has its own rules and its own room, so the files can change while it goes on. The ids of everybody in it are above `last_id`.
    Fight(Rules rules, Room room, u64 seed, u64 last_id = 0);
    ~Fight() = default;

    /// Returns the id of the new player.
    u64 join();
    void leave(u64 id);
    /// One for each of players(), in the same order
    void step(std::span<const Order> orders);

    [[nodiscard]] const Rules& rules() const { return rules_; }
    [[nodiscard]] std::span<const Player> players() const { return players_; }
    [[nodiscard]] std::span<const Enemy> enemies() const { return enemies_; }  ///< The dead ones lie there for a while.
    [[nodiscard]] u32 wave() const { return wave_; }
    [[nodiscard]] u32 kills() const { return kills_; }
    [[nodiscard]] u32 left() const;  ///< Enemies of this wave
    [[nodiscard]] bool lost() const;  ///< Nobody is alive.
    [[nodiscard]] u64 lastId() const { return last_id_; }
    /// What the cameras should feel of this step, from 0 to 1
    [[nodiscard]] f32 shake() const { return shake_; }

  private:
    void nextWave();
    void spawn();
    void think(Enemy& enemy);
    /// Everybody goes as far as there is room.
    void walk();
    /// The moment in which the weapon is there
    void strike(Player& by);
    void strike(Enemy& by);
    void hurt(Fighter& who, const Fighter& by, bool is_player);
    /// The direction around everything that stands there
    [[nodiscard]] vec2f wayTo(const Player& player, const Enemy& who);
    [[nodiscard]] const Player* nearest(vec2f pos) const;

  private:
    const Rules rules_;  // Every fighter points to its kind in here.
    const Room room_;
    const Ground ground_;
    RNG rng_;
    std::vector<Player> players_;
    std::vector<Enemy> enemies_;
    std::vector<CircleBody> bodies_;
    PathGrid paths_;
    std::map<std::pair<u64, const Kind*>, PathFlow> flows_;  // To each player, for each kind of enemy
    u64 last_id_;
    u32 wave_ = 0;
    u32 to_come_ = 0;
    f32 wait_ = 0.0F;  // Until the next wave or the next one of a wave
    u32 kills_ = 0;
    f32 shake_ = 0.0F;
};
}  // namespace arena
