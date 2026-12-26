#include "Fight.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "mle/client/GameClock.h"

namespace arena {
namespace {
constexpr f32 STEP = GameClock::STEP_SECONDS;
constexpr f32 PI = std::numbers::pi_v<f32>;

constexpr u32 PLAYER = 1U;
constexpr u32 ENEMY = 2U;
constexpr u32 THING = 4U;

constexpr f32 DASH_SPEED = 12.0F;
constexpr f32 DASH_SECONDS = 0.28F;
constexpr f32 WALK_IN_ATTACK = 0.4F;  // Of the usual speed
constexpr f32 KNOCK = 7.0F;           // Meters in a second for a weight of 1
constexpr f32 ARC = -0.1F;            // Cosine of the angle to the side that a weapon reaches
constexpr f32 TURN = 9.0F;            // Radians in a second
constexpr f32 LIES = 3.0F;            // Seconds until a dead one sinks into the ground
constexpr f32 SINKS = 1.0F;
constexpr f32 EARLY = 0.15F;  // Seconds before its time in which a press still counts
constexpr f32 DETOUR = 0.5F;  // Seconds for which somebody goes around on the same side
constexpr f32 STUCK = 0.25F;
constexpr f32 SPAWN_PAUSE = 0.4F;
constexpr f32 SPAWN_AWAY = 4.5F;  // From the player

f32 angleOf(vec2f way) {
    return std::atan2(way.x, -way.y);
}
f32 turned(f32 from, f32 to, f32 most) {
    return from + std::clamp(std::remainder(to - from, 2.0F * PI), -most, most);
}
vec2f normalOr(vec2f way, vec2f other) {
    const f32 length = glm::length(way);
    return length > 0.001F ? way / length : other;
}
}  // namespace

vec2f Fighter::front() const {
    return {std::sin(angle), -std::cos(angle)};
}

bool Fighter::play(const std::string& clip, const AnimPlay& how) {
    const auto found = kind->clips.find(clip);
    if (found == kind->clips.end()) {
        return false;
    }
    anim.play(found->second, how);
    return true;
}

void Fighter::become(State next) {
    state = next;
    seconds = 0.0F;
}

Fight::Fight(Rules rules, Room room, u64 seed) :
    rules_(std::move(rules)),
    room_(std::move(room)),
    walls_(room_.walls(THING)),
    rng_(seed),
    wait_(rules_.waves.pause) {
    player_.kind = &rules_.player;
    player_.id = last_id_;
    player_.health = rules_.player.health;
    player_.play("idle");
    animate(player_);
    player_.place = player_.place.now;
}

u32 Fight::left() const {
    return to_come_ + as<u32>(std::ranges::count_if(enemies_, &Fighter::alive));
}

void Fight::step(const Order& order) {
    shake_ = 0.0F;
    nextWave();
    command(order);
    for (Fighter& enemy : enemies_) {
        think(enemy);
    }
    walk();
    animate(player_);
    for (Fighter& enemy : enemies_) {
        animate(enemy);
    }
    std::erase_if(enemies_, [](const Fighter& enemy) { return !enemy.alive() && enemy.seconds > LIES + SINKS; });
}

void Fight::nextWave() {
    wait_ -= STEP;
    if (left() == 0 && wave_ > 0 && wait_ < -STEP) {
        wait_ = rules_.waves.pause;  // The last one has just died.
        return;
    }
    if (wait_ > 0.0F || !player_.alive()) {
        return;
    }
    if (left() == 0) {
        to_come_ = rules_.waves.first + (rules_.waves.more * wave_);
        ++wave_;
        player_.health = std::min(player_.health + rules_.waves.heal, player_.kind->health);
    }
    if (to_come_ > 0 && left() - to_come_ < rules_.waves.most) {
        --to_come_;
        spawn();
        wait_ = SPAWN_PAUSE;
    }
}

void Fight::spawn() {
    const auto* kind = rng_.pick(std::span{rules_.enemies}, [this](const Kind& one) { return one.wave <= std::max(wave_, 1U) ? one.share : 0.0F; });
    if (kind == nullptr) {
        return;
    }
    const auto is_free = [&](vec2f pos) {
        return glm::distance(pos, player_.pos) > SPAWN_AWAY && std::ranges::none_of(room_.things, [&](const auto& thing) {
                   return thing.radius > 0.0F && glm::distance(pos, thing.pos()) < thing.radius + kind->radius;
               });
    };
    vec2f pos{0.0F};
    for (int i = 0; i < 30; ++i) {  // In a room that is full, the last one counts.
        const vec2f end = (room_.size * 0.5F) - kind->radius;
        pos = {rng_.rngf(-end.x, end.x), rng_.rngf(-end.y, end.y)};
        if (is_free(pos)) {
            break;
        }
    }
    Fighter& enemy = enemies_.emplace_back(Fighter{.kind = kind, .id = ++last_id_, .state = Fighter::State::SPAWNING, .health = kind->health, .pos = pos});
    enemy.angle = angleOf(player_.pos - pos);
    if (!enemy.play("spawn")) {
        enemy.become(Fighter::State::FREE);
        enemy.play("idle");
    }
    enemy.anim.advance(0.0F);
    enemy.place = cook::Transform{.position = {pos, 0.0F}, .rotation = glm::angleAxis(enemy.angle, vec3f{0, 0, 1})};
}

void Fight::command(const Order& order) {
    using enum Fighter::State;
    dash_pause_ = std::max(dash_pause_ - STEP, 0.0F);
    wants_dash_ = order.dash ? EARLY : wants_dash_ - STEP;
    wants_attack_ = order.attack ? EARLY : wants_attack_ - STEP;
    player_.walk = {};
    if (!player_.alive()) {
        return;
    }
    if (player_.state == DASHING && player_.seconds >= DASH_SECONDS) {
        player_.become(FREE);
    }
    if (wants_dash_ > 0.0F && dash_pause_ == 0.0F && player_.state != DASHING) {
        dash_ = normalOr(order.move, player_.front());
        dash_pause_ = DASH_PAUSE;
        wants_dash_ = 0.0F;
        player_.become(DASHING);
        player_.play("dash", {.fade = 0.05F, .restart = true});
    }
    if (player_.state == DASHING) {
        player_.angle = angleOf(dash_);
        player_.walk = dash_ * DASH_SPEED;
        return;
    }
    player_.angle = turned(player_.angle, angleOf(normalOr(order.aim - player_.pos, player_.front())), TURN * 2.0F * STEP);
    if (player_.state == FREE && wants_attack_ > 0.0F && player_.pause == 0.0F) {
        const AnimPlay how{.fade = 0.08F, .speed = player_.kind->attack_speed, .restart = true};
        if (player_.attacks++ % 2 == 0 || !player_.play("attack_2", how)) {
            player_.play("attack", how);
        }
        player_.become(ATTACKING);
        wants_attack_ = 0.0F;
    }
    player_.walk = order.move * player_.kind->speed * (player_.state == ATTACKING ? WALK_IN_ATTACK : 1.0F);
    if (player_.state != FREE) {
        return;
    }
    if (glm::length(order.move) < 0.05F) {
        player_.play("idle");
        return;
    }
    const f32 ahead = glm::dot(order.move, player_.front());
    const f32 left = (player_.front().x * order.move.y) - (player_.front().y * order.move.x);
    const char* side = left > 0.0F ? "run_left" : "run_right";
    const char* clip = std::abs(ahead) < std::abs(left) ? side : ahead > 0.0F ? "run" : "run_back";
    player_.play(clip, {.speed = glm::length(player_.walk) / player_.kind->feet});
}

vec2f Fight::wayAround(Fighter& who, vec2f target) const {
    const vec2f straight = normalOr(target - who.pos, {0.0F, 0.0F});
    vec2f way = straight;
    for (const auto& thing : room_.things) {
        const vec2f to = thing.pos() - who.pos;
        const f32 ahead = glm::dot(to, straight);
        const f32 left = (straight.x * to.y) - (straight.y * to.x);
        const f32 room = thing.radius + who.kind->radius + 0.1F;
        if (thing.radius == 0.0F || ahead <= 0.0F || ahead > std::min(room + 0.8F, glm::distance(target, who.pos)) || std::abs(left) > room) {
            continue;
        }
        if (who.detour <= 0.0F) {
            who.side = left > 0.0F ? -1.0F : 1.0F;  // The shorter one
        }
        who.detour = DETOUR;
        way += normalOr(vec2f{-to.y, to.x}, {}) * who.side * 2.0F;
    }
    return normalOr(way, straight);
}

void Fight::think(Fighter& enemy) {
    using enum Fighter::State;
    enemy.walk = {};
    if (enemy.state != FREE && enemy.state != ATTACKING) {
        return;
    }
    const vec2f to_player = player_.pos - enemy.pos;
    const f32 distance = glm::length(to_player);
    const bool is_there = distance < enemy.kind->reach + (player_.kind->radius * 0.5F);
    const vec2f way = is_there ? normalOr(to_player, enemy.front()) : wayAround(enemy, player_.pos);
    // In a blow it hardly turns, so somebody who is quick gets behind it.
    enemy.angle = turned(enemy.angle, angleOf(way), TURN * STEP * (enemy.state == ATTACKING ? 0.1F : 1.0F));
    if (enemy.state == ATTACKING) {
        return;
    }
    if (!player_.alive() || (is_there && enemy.pause > 0.0F)) {
        enemy.play("idle");
    } else if (is_there) {
        enemy.become(ATTACKING);
        enemy.play("attack", {.speed = enemy.kind->attack_speed, .restart = true});
    } else {
        enemy.walk = way * enemy.kind->speed;
        enemy.play("run", {.speed = enemy.kind->speed / enemy.kind->feet});
    }
}

void Fight::walk() {
    bodies_.clear();
    const auto add = [&](Fighter& who, u32 is, u32 stops_at) {
        who.knock *= 0.88F;
        bodies_.push_back({.id = who.id,
                           .pos = who.pos,
                           .move = (who.walk + who.knock) * STEP,
                           .radius = who.kind->radius,
                           .weight = who.kind->weight,
                           .layers = is,
                           .stops_at = stops_at});
    };
    // Nobody stops a dash, but the furniture does. And the dead are in nobody's way.
    add(player_, PLAYER, player_.state == Fighter::State::DASHING || !player_.alive() ? THING : THING | ENEMY);
    for (Fighter& enemy : enemies_) {
        add(enemy, ENEMY, enemy.alive() ? THING | ENEMY | PLAYER : THING);
    }
    for (const auto& thing : room_.things) {
        if (thing.radius > 0.0F) {
            bodies_.push_back({.id = last_id_ + bodies_.size() + 1, .pos = thing.pos(), .radius = thing.radius, .weight = INFINITY, .layers = THING});
        }
    }
    separate(bodies_, walls_);
    player_.pos = bodies_[0].pos;
    for (usize i = 0; i < enemies_.size(); ++i) {
        Fighter& enemy = enemies_[i];
        const f32 way = glm::distance(std::exchange(enemy.pos, bodies_[i + 1].pos), bodies_[i + 1].pos);
        enemy.stuck = way < glm::length(enemy.walk) * STEP * 0.3F ? enemy.stuck + STEP : 0.0F;
        if (enemy.stuck > STUCK) {  // There is a wall, or something else. Then around the other side.
            enemy.side = -enemy.side;
            enemy.stuck = 0.0F;
        }
    }
}

void Fight::animate(Fighter& who) {
    using enum Fighter::State;
    who.seconds += STEP;
    who.pause = std::max(who.pause - STEP, 0.0F);
    who.detour = std::max(who.detour - STEP, 0.0F);
    who.anim.advance(STEP, [&](const cook::ClipInfo::Event& event) {
        if (event.name == "hit" && who.state == ATTACKING) {
            strike(who);
        }
    });
    if ((who.state == ATTACKING || who.state == STRUCK || who.state == SPAWNING) && who.anim.done()) {
        who.pause = who.state == ATTACKING ? who.kind->attack_pause : 0.0F;
        who.become(FREE);
    }
    const f32 sunk = who.alive() || &who == &player_ ? 0.0F : std::max(who.seconds - LIES, 0.0F) / SINKS;
    who.place.move({.position = {who.pos, -sunk}, .rotation = glm::angleAxis(who.angle, vec3f{0, 0, 1})});
}

void Fight::strike(Fighter& by) {
    const auto hits = [&](Fighter& who) {
        const vec2f to = who.pos - by.pos;
        const f32 distance = glm::length(to) - who.kind->radius;
        if (who.alive() && who.state != Fighter::State::DASHING && distance < by.kind->reach && glm::dot(normalOr(to, by.front()), by.front()) > ARC) {
            hurt(who, by);
        }
    };
    if (&by != &player_) {
        hits(player_);
        return;
    }
    std::ranges::for_each(enemies_, hits);
}

void Fight::hurt(Fighter& who, const Fighter& by) {
    using enum Fighter::State;
    who.health = std::max(who.health - by.kind->damage, 0.0F);
    who.knock = normalOr(who.pos - by.pos, by.front()) * (KNOCK / std::max(who.kind->weight, 1.0F));
    const bool is_player = &who == &player_;
    shake_ = std::max(shake_, is_player ? 0.7F : 0.4F);
    if (who.health == 0.0F) {
        who.become(DEAD);
        who.play("death", {.fade = 0.08F, .restart = true});
        kills_ += is_player ? 0 : 1;
        shake_ = is_player ? 1.0F : 0.5F;
    } else if (!is_player && who.play("hit", {.fade = 0.05F, .restart = true})) {  // Who has no such clip goes on.
        who.become(STRUCK);
    }
}
}  // namespace arena
