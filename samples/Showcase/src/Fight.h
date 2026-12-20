#pragma once

#include <entt/entt.hpp>
#include <optional>
#include <span>
#include <vector>

#include "Place.h"
#include "mle/game/Crowd.h"
#include "mle/game/Paths.h"
#include "mle/game/SpatialGrid.h"
#include "mle/scene/Moving.h"
#include "mle/utils/Color.h"
#include "mle/utils/RNG.h"

namespace showcase {
using namespace mle;

// Everything in the fight is an entity, and what it is made of says what it does: a fireball is a Body that is a Shot and has a Glow. Each rule is a loop over
// all that have the parts it needs. Whoever shows them can add parts of his own, see Swarm.

struct Body {
    Moving<vec3f> pos{};
    f32 radius = 0.3F;
};
/// It is a lamp of the size of its body.
struct Glow {
    Color color = Color::WHITE;
    f32 power = 1.0F;
    f32 reach = 4.0F;
};

enum class FoeKind : u8 { SPIDER, SKELETON, BRUTE };
struct Foe {
    FoeKind kind = FoeKind::SPIDER;
    f32 health = 1.0F;
    vec2f walk{0.0F};     ///< In this step
    vec2f knock{0.0F};    ///< Meters per second that something pushes it with
    Moving<f32> angle{};  ///< 0 looks along -y.
    f32 spared = 0.0F;    ///< For so many seconds orbs and bolts do nothing to it. Fireballs always do.
    bool bites = false;
};
/// A foe that comes out of the ground, and after so many seconds it runs
struct Rising {
    f32 left = 1.0F;
};
/// A foe that has fallen, for so many seconds
struct Dying {
    f32 seconds = 0.0F;
};

struct Shot {
    vec3f speed{0.0F};
    f32 left = 1.0F;  ///< Seconds
    f32 damage = 1.0F;
    f32 blast = 0.0F;                  ///< Radius of what it does when it hits something. 0: it is a bolt, and goes through some of them.
    u32 pierces = 0;                   ///< Through so many
    entt::entity target = entt::null;  ///< It turns to this one.
};
/// Goes around the player
struct Orb {
    f32 angle = 0.0F;
};
struct Gem {
    u32 worth = 1;
    f32 seconds = 0.0F;
    f32 speed = 0.0F;  ///< To the player. 0: it has not seen him.
};

/// The rules of a small game in which the weapons fire on their own, without a picture and without sound. The same steps give the same fight.
class Fight final {
  public:
    /// What the panel says, and who is there
    struct In {
        CircleBody player{};
        usize most = 200;    ///< Foes
        f32 pace = 1.0F;     ///< How fast they come
        bool plays = false;  ///< Somebody does. If not, nobody gets hurt, there are no new levels, and it does not get any harder.
        bool is_safe = false;
    };
    /// Something to see or to hear in this step
    struct Event {
        enum class What : u8 { FIRE, BOLTS, HIT, KILL, BLAST, GEM, LEVEL, OVERRUN };
        What what = What::HIT;
        vec3f pos{0.0F};
        Color color = Color::WHITE;
    };
    struct Run {
        u32 level = 1;
        u32 kills = 0;
        f32 seconds = 0.0F;
    };
    /// What the player has on this level. Each level is one more of something, up to a limit: with more orbs, not all of their lamps could throw shadows.
    struct Weapons {
        u32 fireballs = 1;
        u32 orbs = 1;
        u32 bolts = 0;
    };

    explicit Fight(const Place& place);

    /// A new one, from the beginning. To look at, it begins with many weapons and many foes.
    void begin(bool is_to_look_at);
    void step(f32 dt, const In& in);

    [[nodiscard]] entt::registry& registry() { return registry_; }
    [[nodiscard]] const entt::registry& registry() const { return registry_; }
    [[nodiscard]] std::span<const Event> events() const { return events_; }
    [[nodiscard]] const Run& run() const { return run_; }
    [[nodiscard]] const std::optional<Run>& last() const { return last_; }  ///< The one before, when it has ended in a defeat
    [[nodiscard]] Weapons weapons() const;
    [[nodiscard]] f32 health() const { return health_; }  ///< Up to 1
    [[nodiscard]] f32 progress() const;                   ///< To the next level, 0 to 1
    [[nodiscard]] static f32 speedOf(FoeKind kind);       ///< Meters per second

  private:
    void spawn(f32 dt, const In& in);
    void rise(FoeKind kind, vec2f player);
    void chase(f32 dt, const In& in);
    /// So shots and orbs find them
    void sort();
    void shoot(f32 dt, vec2f player);
    void throwFireballs(vec2f player);
    void circle(f32 dt, vec2f player);
    void fly(f32 dt);
    /// False: it has come to its end.
    bool flyOne(f32 dt, Body& body, Shot& shot);
    void blast(vec3f pos, const Shot& shot);
    void hurt(entt::entity who, f32 damage, vec2f push);
    void collect(f32 dt, const In& in);
    void bury(f32 dt);
    void bite(f32 dt, const In& in);
    void tell(Event::What what, vec3f pos, const Color& color = Color::WHITE) { events_.push_back({.what = what, .pos = pos, .color = color}); }

  private:
    vec2f middle_;
    vec2f reach_;
    std::vector<Wall> walls_;
    std::vector<CircleBody> obstacles_;
    PathGrid paths_;
    PathFlow flow_;  // To the player
    RNG rng_{11};
    entt::registry registry_;

    Run run_;
    std::optional<Run> last_;
    f32 health_ = 1.0F;
    u32 gems_ = 0;  // Of this level
    f32 until_foe_ = 0.0F;
    f32 until_fire_ = 0.0F;
    f32 until_bolts_ = 0.0F;
    f32 turn_ = 0.0F;  // Of the orbs

    // Of this step
    std::vector<Event> events_;
    std::vector<CircleBody> bodies_;
    SpatialGrid grid_;
    std::vector<entt::entity> sorted_;  // By their numbers in grid_
    std::vector<std::pair<f32, entt::entity>> nearest_;
    struct Drop {
        vec3f pos{0.0F};
        u32 worth = 1;
    };
    std::vector<Drop> drops_;
};
}  // namespace showcase
