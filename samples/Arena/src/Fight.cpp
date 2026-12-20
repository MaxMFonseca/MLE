#include "Fight.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <utility>

#include "mle/game/GameClock.h"

namespace arena {
namespace {
constexpr f32 STEP = GameClock::STEP_SECONDS;
constexpr f32 PI = std::numbers::pi_v<f32>;

constexpr u32 PLAYER = 1U;
constexpr u32 ENEMY = 2U;
constexpr u32 THING = 4U;

constexpr f32 DASH_SPEED = 12.0F;
constexpr f32 DASH_SECONDS = 0.28F;
constexpr f32 WALK_IN_ATTACK = 0.7F;  // Of the usual speed
constexpr f32 KNOCK = 7.0F;           // Meters in a second for a weight of 1
constexpr f32 TURN = 9.0F;            // Radians in a second
constexpr f32 LIES = 3.0F;            // Seconds until a dead one sinks into the ground
constexpr f32 SINKS = 1.0F;
constexpr f32 EARLY = 0.15F;  // Seconds before its time in which a press still counts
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

CircleBody bodyOf(Fighter& who, u32 is, u32 stops_at) {
    who.knock *= 0.88F;
    return {.id = who.id,
            .pos = who.pos,
            .move = (who.walk + who.knock) * STEP,
            .radius = who.kind->radius,
            .weight = who.kind->weight,
            .layers = is,
            .stops_at = stops_at};
}
/// Nobody stops a dash, but the furniture does. And the dead are in nobody's way.
CircleBody bodyOf(Player& player) {
    return bodyOf(player, PLAYER, player.state == Fighter::State::DASHING || !player.alive() ? THING : THING | ENEMY);
}

/// The time goes on. Returns whether a blow hits in this step.
bool settle(Fighter& who) {
    using enum Fighter::State;
    const f32 before = std::exchange(who.seconds, who.seconds + STEP);
    who.pause = std::max(who.pause - STEP, 0.0F);
    if (who.state != ATTACKING && who.state != STRUCK && who.state != SPAWNING) {
        return false;
    }
    const Moment moment = who.kind->moment(who.act) != nullptr ? *who.kind->moment(who.act) : Moment{};
    const bool hits = who.state == ATTACKING && before * who.act_speed < moment.hits && who.seconds * who.act_speed >= moment.hits;
    if (who.seconds * who.act_speed >= moment.lasts) {
        who.pause = who.state == ATTACKING ? who.kind->attack_pause : 0.0F;
        who.become(FREE);
    }
    return hits;
}

/// Every cell that a thing touches is blocked. So who fits between two of them in the grid fits there in the room too.
PathGrid pathsIn(const Room& room) {
    constexpr f32 CELL = 0.25F;
    const vec2i end = glm::max(vec2i{glm::floor(room.size * 0.5F / CELL)}, vec2i{1});
    PathGrid ret{-end, end * 2, CELL};
    for (const auto& thing : room.things) {
        if (thing.radius <= 0.0F) {
            continue;
        }
        const vec2i first = ret.cellAt(thing.pos() - thing.radius);
        const vec2i last = ret.cellAt(thing.pos() + thing.radius);
        for (int y = first.y; y <= last.y; ++y) {
            for (int x = first.x; x <= last.x; ++x) {
                const vec2f corner = vec2f(x, y) * CELL;
                if (glm::distance(glm::clamp(thing.pos(), corner, corner + CELL), thing.pos()) < thing.radius) {
                    ret.block({x, y});
                }
            }
        }
    }
    return ret;
}

/// What the feet do on this way
void walkAs(Player& player, vec2f move) {
    player.legs = Act::IDLE;
    player.legs_speed = 1.0F;
    if (glm::length(move) < 0.05F) {
        return;
    }
    const f32 ahead = glm::dot(move, player.front());
    const f32 left = (player.front().x * move.y) - (player.front().y * move.x);
    const Act side = left > 0.0F ? Act::RUN_LEFT : Act::RUN_RIGHT;
    player.legs = std::abs(ahead) < std::abs(left) ? side : ahead > 0.0F ? Act::RUN : Act::RUN_BACK;
    player.legs_speed = glm::length(player.walk) / player.kind->feet;
}

/// What a player does with an order
void command(Player& player, const Order& order) {
    using enum Fighter::State;
    player.dash_pause = std::max(player.dash_pause - STEP, 0.0F);
    player.wants_dash = order.dash ? EARLY : player.wants_dash - STEP;
    player.wants_attack = order.attack ? EARLY : player.wants_attack - STEP;
    player.walk = {};
    if (!player.alive()) {
        return;
    }
    if (player.state == DASHING && player.seconds >= DASH_SECONDS) {
        player.become(FREE);
    }
    if (player.wants_dash > 0.0F && player.dash_pause == 0.0F && player.state != DASHING) {
        player.dash = normalOr(order.move, player.front());
        player.dash_pause = Player::DASH_PAUSE;
        player.wants_dash = 0.0F;
        player.become(DASHING);
        player.begin(Act::DASH);
    }
    if (player.state == DASHING) {
        player.angle = angleOf(player.dash);
        player.walk = player.dash * DASH_SPEED;
        return;
    }
    player.angle = turned(player.angle, angleOf(normalOr(order.aim - player.pos, player.front())), TURN * 2.0F * STEP);
    if (player.state == FREE && player.wants_attack > 0.0F && player.pause == 0.0F) {
        const bool is_second = player.attacks++ % 2 == 1 && player.kind->moment(Act::ATTACK_2) != nullptr;
        player.begin(is_second ? Act::ATTACK_2 : Act::ATTACK, player.kind->attack_speed);
        player.become(ATTACKING);
        player.wants_attack = 0.0F;
    }
    player.walk = order.move * player.kind->speed * (player.state == ATTACKING ? WALK_IN_ATTACK : 1.0F);
    walkAs(player, order.move);
    if (player.state == FREE) {
        player.keep(player.legs, player.legs_speed);
    }
}
}  // namespace

vec2f Fighter::front() const {
    return {std::sin(angle), -std::cos(angle)};
}

f32 Fighter::sunk() const {
    return alive() ? 0.0F : std::max(seconds - LIES, 0.0F) / SINKS;
}

void Fighter::begin(Act next, f32 speed) {
    keep(next, speed);
    ++acts;
}

void Fighter::keep(Act next, f32 speed) {
    act = next;
    act_speed = speed;
}

void Fighter::become(State next) {
    state = next;
    seconds = 0.0F;
}

Ground::Ground(const Room& room) :
    walls_(room.walls(THING)) {
    for (const auto& thing : room.things) {
        if (thing.radius > 0.0F) {
            // From the other end, so nobody else has such an id.
            things_.push_back({.id = ~u64{0} - things_.size(), .pos = thing.pos(), .radius = thing.radius, .weight = INFINITY, .layers = THING});
        }
    }
}

void Ground::step(Player& player, const Order& order) const {
    command(player, order);
    std::vector<CircleBody> bodies{bodyOf(player)};
    std::ranges::copy(things_, std::back_inserter(bodies));
    separate(bodies, walls_);
    player.pos = bodies[0].pos;
    std::ignore = settle(player);
}

Fight::Fight(Rules rules, Room room, u64 seed, u64 last_id) :
    rules_(std::move(rules)),
    room_(std::move(room)),
    ground_(room_),
    rng_(seed),
    paths_(pathsIn(room_)),
    last_id_(last_id),
    wait_(rules_.waves.pause) {
}

u64 Fight::join() {
    u8 number = 0;
    while (std::ranges::contains(players_, number, &Player::number)) {
        ++number;
    }
    Player& player = players_.emplace_back();
    player.number = number;
    player.kind = &rules_.player;
    player.id = ++last_id_;
    player.health = rules_.player.health;
    return player.id;
}

void Fight::leave(u64 id) {
    std::erase_if(players_, [id](const Player& player) { return player.id == id; });
    std::erase_if(flows_, [id](const auto& one) { return one.first.first == id; });
}

u32 Fight::left() const {
    return to_come_ + as<u32>(std::ranges::count_if(enemies_, &Enemy::alive));
}

bool Fight::lost() const {
    return std::ranges::none_of(players_, &Player::alive);
}

const Player* Fight::nearest(vec2f pos) const {
    const Player* ret = nullptr;
    for (const Player& player : players_) {
        if (player.alive() && (ret == nullptr || glm::distance(player.pos, pos) < glm::distance(ret->pos, pos))) {
            ret = &player;
        }
    }
    return ret;
}

void Fight::step(std::span<const Order> orders) {
    shake_ = 0.0F;
    nextWave();
    for (usize i = 0; i < players_.size(); ++i) {
        command(players_[i], i < orders.size() ? orders[i] : Order{});
    }
    for (Enemy& enemy : enemies_) {
        think(enemy);
    }
    walk();
    for (Player& player : players_) {
        if (settle(player)) {
            strike(player);
        }
    }
    for (Enemy& enemy : enemies_) {
        if (settle(enemy)) {
            strike(enemy);
        }
    }
    std::erase_if(enemies_, [](const Enemy& enemy) { return enemy.sunk() > 1.0F; });
}

void Fight::nextWave() {
    wait_ -= STEP;
    if (left() == 0 && wave_ > 0 && wait_ < -STEP) {
        wait_ = rules_.waves.pause;  // The last one has just died.
        return;
    }
    if (wait_ > 0.0F || lost()) {
        return;
    }
    if (left() == 0) {
        to_come_ = rules_.waves.first + (rules_.waves.more * wave_);
        ++wave_;
        for (Player& player : players_) {
            if (!player.alive()) {  // The others have won for them.
                player.health = 0.0F;
                player.become(Fighter::State::FREE);
                player.keep(Act::IDLE);
            }
            player.health = std::clamp(player.health + rules_.waves.heal, 1.0F, player.kind->health);
        }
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
        return std::ranges::all_of(players_, [&](const Player& player) { return glm::distance(pos, player.pos) > SPAWN_AWAY; }) &&
               std::ranges::none_of(room_.things,
                                    [&](const auto& thing) { return thing.radius > 0.0F && glm::distance(pos, thing.pos()) < thing.radius + kind->radius; });
    };
    vec2f pos{0.0F};
    for (int i = 0; i < 30; ++i) {  // In a room that is full, the last one counts.
        const vec2f end = (room_.size * 0.5F) - kind->radius;
        pos = {rng_.rngf(-end.x, end.x), rng_.rngf(-end.y, end.y)};
        if (is_free(pos)) {
            break;
        }
    }
    Enemy& enemy = enemies_.emplace_back();
    enemy.kind = kind;
    enemy.id = ++last_id_;
    enemy.health = kind->health;
    enemy.pos = pos;
    if (const Player* const player = nearest(pos)) {
        enemy.angle = angleOf(player->pos - pos);
    }
    if (kind->moment(Act::SPAWN) != nullptr) {
        enemy.state = Fighter::State::SPAWNING;
        enemy.act = Act::SPAWN;
    }
}

vec2f Fight::wayTo(const Player& player, const Enemy& who) {
    PathFlow& flow = flows_[{player.id, who.kind}];
    paths_.flowTo(player.pos, who.kind->radius, flow);
    const vec2f straight = normalOr(player.pos - who.pos, {0.0F, 0.0F});
    const auto end = paths_.endOf(flow, who.pos);
    // Where the way ends beside a player who stands too narrow, it goes on straight as far as possible.
    if (!end || glm::distance(who.pos, player.pos) <= glm::distance(*end, player.pos) + (who.kind->speed * STEP)) {
        return straight;
    }
    return normalOr(paths_.next(flow, who.pos).value_or(player.pos) - who.pos, straight);
}

void Fight::think(Enemy& enemy) {
    using enum Fighter::State;
    enemy.walk = {};
    if (enemy.state != FREE && enemy.state != ATTACKING) {
        return;
    }
    const Player* const player = nearest(enemy.pos);
    if (player == nullptr) {
        if (enemy.state == FREE) {
            enemy.keep(Act::IDLE);
        }
        return;
    }
    const vec2f to_player = player->pos - enemy.pos;
    const f32 distance = glm::length(to_player);
    const bool is_there = distance < enemy.kind->reach + (player->kind->radius * 0.5F);
    const vec2f way = is_there ? normalOr(to_player, enemy.front()) : wayTo(*player, enemy);
    // In a blow it hardly turns, so somebody who is quick gets behind it.
    enemy.angle = turned(enemy.angle, angleOf(way), TURN * STEP * (enemy.state == ATTACKING ? 0.1F : 1.0F));
    if (enemy.state == ATTACKING) {
        return;
    }
    if (is_there && enemy.pause > 0.0F) {
        enemy.keep(Act::IDLE);
    } else if (is_there) {
        enemy.become(ATTACKING);
        enemy.begin(Act::ATTACK, enemy.kind->attack_speed);
    } else {
        enemy.walk = way * enemy.kind->speed;
        enemy.keep(Act::RUN, enemy.kind->speed / enemy.kind->feet);
    }
}

void Fight::walk() {
    bodies_.clear();
    std::ranges::transform(players_, std::back_inserter(bodies_), [](Player& player) { return bodyOf(player); });
    std::ranges::transform(enemies_, std::back_inserter(bodies_),
                           [](Enemy& enemy) { return bodyOf(enemy, ENEMY, enemy.alive() ? THING | ENEMY | PLAYER : THING); });
    std::ranges::copy(ground_.things_, std::back_inserter(bodies_));
    separate(bodies_, ground_.walls_);
    for (usize i = 0; i < players_.size(); ++i) {
        players_[i].pos = bodies_[i].pos;
    }
    for (usize i = 0; i < enemies_.size(); ++i) {
        enemies_[i].pos = bodies_[players_.size() + i].pos;
    }
}

namespace {
bool reaches(const Fighter& by, const Fighter& who) {
    const vec2f to = who.pos - by.pos;
    return who.alive() && who.state != Fighter::State::DASHING && glm::length(to) - who.kind->radius < by.kind->reach &&
           glm::dot(normalOr(to, by.front()), by.front()) > REACH_SIDES;
}
}  // namespace

void Fight::strike(Player& by) {
    for (Enemy& enemy : enemies_) {
        if (reaches(by, enemy)) {
            hurt(enemy, by, false);
        }
    }
}

void Fight::strike(Enemy& by) {
    for (Player& player : players_) {
        if (reaches(by, player)) {
            hurt(player, by, true);
        }
    }
}

void Fight::hurt(Fighter& who, const Fighter& by, bool is_player) {
    using enum Fighter::State;
    who.health = std::max(who.health - by.kind->damage, 0.0F);
    ++who.hurts;
    who.knock = normalOr(who.pos - by.pos, by.front()) * (KNOCK / std::max(who.kind->weight, 1.0F));
    shake_ = std::max(shake_, is_player ? 0.7F : 0.4F);
    if (who.health == 0.0F) {
        who.become(DEAD);
        who.begin(Act::DEATH);
        kills_ += is_player ? 0 : 1;
        shake_ = is_player ? 1.0F : 0.5F;
    } else if (!is_player && who.kind->moment(Act::HIT) != nullptr) {  // Who has no such moment goes on.
        who.become(STRUCK);
        who.begin(Act::HIT);
    }
}
}  // namespace arena
