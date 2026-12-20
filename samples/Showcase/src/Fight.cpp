#include "Fight.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace showcase {
namespace {
constexpr f32 TWO_PI = 2.0F * std::numbers::pi_v<f32>;
constexpr f32 WAY_RADIUS = 0.4F;  // Of all of them, for their ways around what stands there
constexpr f32 FAR = 8.0F;         // At least so far away from the player they come out of the ground.
constexpr f32 FALLS = 1.3F;       // Seconds until a fallen one is gone
constexpr f32 FIRE_PAUSE = 0.5F;
constexpr f32 FIRE_RANGE = 12.0F;
constexpr f32 BOLTS_PAUSE = 3.0F;
constexpr f32 BOLTS_RANGE = 9.0F;
constexpr f32 ORBS_RADIUS = 2.5F;
constexpr f32 ORBS_SPEED = 2.4F;  // Radians per second
constexpr f32 SPARED = 0.3F;
constexpr f32 SEES_GEM = 3.4F;
constexpr usize MOST_GEMS = 100;

const Color FIRE{"#ff8a3c"};
const Color ORB{"#58b4ff"};

struct Kind {
    f32 radius;
    f32 weight;
    f32 speed;
    f32 health;
    f32 bite;   // Of the health of the player, per second
    f32 rises;  // Seconds
    u32 worth;
    const char* color;  // Of its gem
};
// In the order of FoeKind
constexpr std::array KINDS{
    Kind{.radius = 0.4F, .weight = 1.0F, .speed = 3.3F, .health = 1.0F, .bite = 0.05F, .rises = 0.7F, .worth = 1, .color = "#40e0ff"},
    Kind{.radius = 0.35F, .weight = 1.5F, .speed = 2.5F, .health = 2.0F, .bite = 0.08F, .rises = 1.3F, .worth = 2, .color = "#50ff90"},
    Kind{.radius = 0.7F, .weight = 8.0F, .speed = 1.7F, .health = 14.0F, .bite = 0.25F, .rises = 1.8F, .worth = 8, .color = "#c070ff"},
};
const Kind& kindOf(FoeKind kind) {
    return KINDS.at(std::to_underlying(kind));
}

u32 gemsFor(u32 level) {
    return 3 + (3 * level);
}

/// Characters look to -y when they are not turned.
f32 angleOf(vec2f way) {
    return std::atan2(way.x, -way.y);
}

vec2f normal(vec2f way) {
    const f32 length = glm::length(way);
    return length > 1e-4F ? way / length : vec2f{0.0F, 1.0F};
}
}  // namespace

Fight::Fight(const Place& place) :
    middle_(place.middle),
    reach_(place.reach),
    walls_(place.walls()),
    obstacles_(place.obstacles()),
    paths_(place.paths(place.middle, place.reach * 2.0F)) {
    begin(true);
}

Fight::Weapons Fight::weapons() const {
    const u32 level = run_.level;
    return {.fireballs = std::min(1 + (level / 3), 10U),
            .orbs = std::min(1 + ((level - 1) / 3), 7U),
            .bolts = level > 1 ? std::min(8 + (4 * ((level + 1) / 3)), 48U) : 0};
}

f32 Fight::speedOf(FoeKind kind) {
    return kindOf(kind).speed;
}

f32 Fight::progress() const {
    return as<f32>(gems_) / as<f32>(gemsFor(run_.level));
}

void Fight::begin(bool is_to_look_at) {
    run_ = is_to_look_at ? Run{.level = 13, .kills = 0, .seconds = 120.0F} : Run{};
    health_ = 1.0F;
    gems_ = 0;
    until_foe_ = 0.0F;
    const auto standing = registry_.view<Foe>(entt::exclude<Dying>);
    const std::vector<entt::entity> all{standing.begin(), standing.end()};
    registry_.insert<Dying>(all.begin(), all.end());
    const auto shots = registry_.view<Shot>();
    registry_.destroy(shots.begin(), shots.end());
    const auto gems = registry_.view<Gem>();
    registry_.destroy(gems.begin(), gems.end());
}

void Fight::step(f32 dt, const In& in) {
    events_.clear();
    drops_.clear();
    if (in.plays) {
        run_.seconds += dt;
    }
    spawn(dt, in);
    chase(dt, in);
    sort();
    shoot(dt, in.player.pos);
    circle(dt, in.player.pos);
    fly(dt);
    collect(dt, in);
    bury(dt);
    bite(dt, in);
}

void Fight::rise(FoeKind kind, vec2f player) {
    const vec2f room = reach_ - 1.0F;
    for (i32 i = 0; i < 16; ++i) {  // Nearly always one of the first places is good.
        const vec2f pos = middle_ + vec2f{rng_.rngf(-room.x, room.x), rng_.rngf(-room.y, room.y)};
        if (glm::distance(pos, player) < FAR || paths_.isBlocked(paths_.cellAt(pos))) {
            continue;
        }
        const Kind& what = kindOf(kind);
        const auto entity = registry_.create();
        registry_.emplace<Body>(entity, Body{.pos = vec3f{pos, 0.0F}, .radius = what.radius});
        registry_.emplace<Foe>(entity, Foe{.kind = kind, .health = what.health * (1.0F + (run_.seconds / 200.0F)), .angle = angleOf(player - pos)});
        registry_.emplace<Rising>(entity, Rising{.left = what.rises});
        return;
    }
}

void Fight::spawn(f32 dt, const In& in) {
    until_foe_ -= dt * in.pace * (2.5F + (run_.seconds * 0.1F));
    while (until_foe_ <= 0.0F) {
        until_foe_ += 1.0F;
        const f32 luck = rng_.rngf();
        if (registry_.view<Foe>().size() >= in.most) {
            continue;
        }
        if (run_.seconds > 45.0F && luck < 0.04F) {
            rise(FoeKind::BRUTE, in.player.pos);
        } else {
            rise(luck > 1.0F - std::min(run_.seconds / 120.0F, 0.5F) ? FoeKind::SKELETON : FoeKind::SPIDER, in.player.pos);
        }
    }
}

void Fight::chase(f32 dt, const In& in) {
    for (auto [entity, body, rising] : registry_.view<Body, Rising>().each()) {
        body.pos.move(body.pos.now);
        rising.left -= dt;
        if (rising.left <= 0.0F) {
            registry_.erase<Rising>(entity);
        }
    }

    // Bit 1 is a foe, and bit 2 all that they cannot push away.
    bodies_.assign(obstacles_.begin(), obstacles_.end());
    bodies_.push_back(in.player);
    for (usize i = 0; i < bodies_.size(); ++i) {
        CircleBody& firm = bodies_[i];
        firm = {.id = i, .pos = firm.pos, .radius = firm.radius, .weight = std::numeric_limits<f32>::infinity(), .layers = 2, .stops_at = 1};
    }
    const usize first = bodies_.size();
    paths_.flowTo(in.player.pos, WAY_RADIUS, flow_);
    const auto foes = registry_.view<Body, Foe>(entt::exclude<Rising, Dying>);
    for (auto [entity, body, foe] : foes.each()) {
        const vec2f pos{body.pos.now};
        const auto next = paths_.next(flow_, pos);
        const vec2f way = (next ? *next : in.player.pos) - pos;
        const Kind& kind = kindOf(foe.kind);
        foe.walk = normal(way) * std::min(kind.speed * dt, glm::length(way));
        bodies_.push_back({.id = first + entt::to_integral(entity),
                           .pos = pos,
                           .move = foe.walk + (foe.knock * dt),
                           .radius = body.radius,
                           .weight = kind.weight,
                           .layers = 1,
                           .stops_at = 3});
        foe.knock *= std::exp2(-dt / 0.07F);
        foe.spared -= dt;
    }
    separate(bodies_, walls_);

    usize number = first;
    for (auto [entity, body, foe] : foes.each()) {
        const vec2f pos = bodies_[number++].pos;
        body.pos.move({pos, 0.0F});
        const vec2f to_player = in.player.pos - pos;
        foe.bites = glm::length(to_player) < body.radius + in.player.radius + 0.3F;
        const f32 turn = std::remainder(angleOf(foe.bites ? to_player : foe.walk) - foe.angle.now, TWO_PI);
        foe.angle.move(foe.angle.now + std::clamp(turn, -9.0F * dt, 9.0F * dt));
    }
}

void Fight::sort() {
    grid_.clear(1.5F);
    sorted_.clear();
    for (auto [entity, body, foe] : registry_.view<Body, Foe>(entt::exclude<Dying>).each()) {
        grid_.add(vec2f{body.pos.now}, body.radius);
        sorted_.push_back(entity);
    }
}

void Fight::shoot(f32 dt, vec2f player) {
    until_fire_ -= dt;
    until_bolts_ -= dt;
    const auto weapons = this->weapons();
    if (until_fire_ <= 0.0F && !grid_.at(Circle{player, FIRE_RANGE}).empty()) {
        until_fire_ = FIRE_PAUSE;
        throwFireballs(player);
    }
    if (weapons.bolts > 0 && until_bolts_ <= 0.0F && !grid_.at(Circle{player, BOLTS_RANGE}).empty()) {
        until_bolts_ = BOLTS_PAUSE;
        const f32 begin = rng_.rngf(0.0F, TWO_PI);
        for (u32 i = 0; i < weapons.bolts; ++i) {
            const f32 part = as<f32>(i) / as<f32>(weapons.bolts);
            const f32 angle = begin + (part * TWO_PI);
            const vec3f way{std::cos(angle), std::sin(angle), 0.0F};
            const auto bolt = registry_.create();
            registry_.emplace<Body>(bolt, Body{.pos = vec3f{player, 0.8F} + (way * 0.6F), .radius = 0.09F});
            registry_.emplace<Shot>(bolt, Shot{.speed = way * 10.0F, .left = 1.2F, .damage = 1.5F, .pierces = 3});
            registry_.emplace<Glow>(bolt, Glow{.color = Color::fromHSVA({part * 360.0F, 0.75F, 1.0F, 1.0F}), .power = 0.7F, .reach = 4.0F});
        }
        tell(Event::What::BOLTS, {player, 0.8F});
    }
}

void Fight::throwFireballs(vec2f player) {
    nearest_.clear();
    for (const u32 number : grid_.at(Circle{player, FIRE_RANGE})) {
        nearest_.emplace_back(glm::distance(vec2f{registry_.get<Body>(sorted_[number]).pos.now}, player), sorted_[number]);
    }
    const usize count = std::min<usize>(weapons().fireballs, nearest_.size());
    std::ranges::partial_sort(nearest_, nearest_.begin() + as<std::ptrdiff_t>(count));
    for (usize i = 0; i < count; ++i) {
        const auto target = nearest_[i].second;
        const vec2f way = normal(vec2f{registry_.get<Body>(target).pos.now} - player);
        // Not straight at it, so many of them fan out and come together again.
        const f32 aside = rng_.rngf(-0.9F, 0.9F);
        const vec2f turned{(way.x * std::cos(aside)) - (way.y * std::sin(aside)), (way.x * std::sin(aside)) + (way.y * std::cos(aside))};
        const auto ball = registry_.create();
        registry_.emplace<Body>(ball, Body{.pos = vec3f{player + (turned * 0.6F), 1.0F}, .radius = 0.16F});
        registry_.emplace<Shot>(ball, Shot{.speed = vec3f{turned * 8.5F, 0.0F}, .left = 2.0F, .damage = 2.0F, .blast = 1.6F, .target = target});
        registry_.emplace<Glow>(ball, Glow{.color = FIRE, .power = 2.0F, .reach = 7.0F});
    }
    tell(Event::What::FIRE, {player, 1.0F});
}

void Fight::circle(f32 dt, vec2f player) {
    const usize count = weapons().orbs;
    const auto orbs = registry_.view<Orb>();
    while (orbs.size() > count) {
        registry_.destroy(orbs.back());
    }
    turn_ = std::remainder(turn_ + (ORBS_SPEED * dt), TWO_PI);
    const auto place_of = [&](f32 angle) { return vec3f{player + (vec2f{std::cos(turn_ + angle), std::sin(turn_ + angle)} * ORBS_RADIUS), 0.8F}; };
    while (orbs.size() < count) {
        const auto orb = registry_.create();
        registry_.emplace<Orb>(orb);
        registry_.emplace<Body>(orb, Body{.pos = place_of(0.0F), .radius = 0.18F});
        registry_.emplace<Glow>(orb, Glow{.color = ORB, .power = 1.4F, .reach = 6.0F});
    }
    usize number = 0;
    for (auto [entity, orb, body] : registry_.view<Orb, Body>().each()) {
        const f32 goal = as<f32>(number++) / as<f32>(count) * TWO_PI;
        orb.angle += (goal - orb.angle) * (1.0F - std::exp2(-dt / 0.15F));  // They make room for a new one.
        body.pos.move(place_of(orb.angle));
        for (const u32 near : grid_.at(Circle{vec2f{body.pos.now}, body.radius + 0.15F})) {
            Foe& foe = registry_.get<Foe>(sorted_[near]);
            if (foe.spared <= 0.0F) {
                foe.spared = SPARED;
                hurt(sorted_[near], 1.0F, normal(vec2f{body.pos.now} - player) * 7.0F);
            }
        }
    }
}

bool Fight::flyOne(f32 dt, Body& body, Shot& shot) {
    if (registry_.valid(shot.target) && !registry_.all_of<Dying>(shot.target)) {
        const vec2f way = normal(vec2f{registry_.get<Body>(shot.target).pos.now - body.pos.now});
        const f32 speed = glm::length(shot.speed);
        shot.speed = vec3f{normal(vec2f{shot.speed} + (way * (speed * 7.0F * dt))) * speed, 0.0F};
    }
    const vec2f from{body.pos.now};
    body.pos.move(body.pos.now + (shot.speed * dt));
    const vec2f to{body.pos.now};
    shot.left -= dt;
    for (const u32 number : grid_.along(from, to, body.radius)) {
        const auto who = sorted_[number];
        if (registry_.all_of<Dying>(who)) {
            continue;
        }
        if (shot.blast > 0.0F) {
            return false;
        }
        Foe& foe = registry_.get<Foe>(who);
        if (foe.spared > 0.0F) {
            continue;
        }
        foe.spared = SPARED;
        hurt(who, shot.damage, normal(vec2f{shot.speed}) * 4.0F);
        if (shot.pierces-- == 0) {
            return false;
        }
    }
    const auto touches = [&](const CircleBody& one) { return glm::distance(one.pos, to) < one.radius + body.radius; };
    return shot.left > 0.0F && freeWay(from, to, walls_) >= 1.0F && std::ranges::none_of(obstacles_, touches);
}

void Fight::fly(f32 dt) {
    for (auto [entity, body, shot] : registry_.view<Body, Shot>().each()) {
        if (!flyOne(dt, body, shot)) {
            if (shot.blast > 0.0F) {
                blast(body.pos.now, shot);
            }
            registry_.destroy(entity);
        }
    }
}

void Fight::blast(vec3f pos, const Shot& shot) {
    tell(Event::What::BLAST, pos, FIRE);
    for (const u32 number : grid_.at(Circle{vec2f{pos}, shot.blast})) {
        hurt(sorted_[number], shot.damage, normal(vec2f{registry_.get<Body>(sorted_[number]).pos.now - pos}) * 5.0F);
    }
}

void Fight::hurt(entt::entity who, f32 damage, vec2f push) {
    if (registry_.all_of<Dying>(who)) {
        return;
    }
    auto [body, foe] = registry_.get<Body, Foe>(who);
    const Kind& kind = kindOf(foe.kind);
    foe.health -= damage * (1.0F + (0.08F * as<f32>(run_.level - 1)));
    foe.knock += push / kind.weight;
    const vec3f chest = body.pos.now + vec3f{0.0F, 0.0F, 0.6F};
    if (foe.health > 0.0F) {
        tell(Event::What::HIT, chest);
        return;
    }
    registry_.emplace<Dying>(who);
    registry_.remove<Rising>(who);
    ++run_.kills;
    drops_.push_back({.pos = body.pos.now, .worth = kind.worth});
    tell(Event::What::KILL, chest, Color{kind.color});
}

void Fight::collect(f32 dt, const In& in) {
    u32 taken = 0;
    for (auto [entity, body, gem] : registry_.view<Body, Gem>().each()) {
        gem.seconds += dt;
        const vec2f way = in.player.pos - vec2f{body.pos.now};
        const f32 distance = glm::length(way);
        if (gem.speed > 0.0F || distance < SEES_GEM) {
            gem.speed += 28.0F * dt;
        }
        if (distance < in.player.radius + 0.2F + (gem.speed * dt)) {
            taken += gem.worth;
            tell(Event::What::GEM, body.pos.now);
            registry_.destroy(entity);
            continue;
        }
        body.pos.move({vec2f{body.pos.now} + (normal(way) * gem.speed * dt), 0.4F + (0.08F * std::sin(gem.seconds * 3.0F))});
    }
    for (const Drop& drop : drops_) {
        // When there are many already, one of them gets larger instead.
        if (const auto gems = registry_.view<Gem>(); gems.size() >= MOST_GEMS) {
            registry_.get<Gem>(gems.front()).worth += drop.worth;
            continue;
        }
        const auto kind = std::ranges::find(KINDS, drop.worth, &Kind::worth);
        const auto gem = registry_.create();
        registry_.emplace<Body>(gem, Body{.pos = drop.pos + vec3f{0.0F, 0.0F, 0.4F}, .radius = 0.07F + (0.01F * as<f32>(drop.worth))});
        registry_.emplace<Gem>(gem, Gem{.worth = drop.worth});
        registry_.emplace<Glow>(gem, Glow{.color = Color{kind->color}, .power = 0.3F + (0.05F * as<f32>(drop.worth)), .reach = 3.0F});
    }
    if (!in.plays) {
        return;
    }
    gems_ += taken;
    while (gems_ >= gemsFor(run_.level)) {
        gems_ -= gemsFor(run_.level);
        ++run_.level;
        health_ = std::min(health_ + 0.2F, 1.0F);
        tell(Event::What::LEVEL, {in.player.pos, 0.1F}, ORB);
        // And some air to breathe
        for (const u32 number : grid_.at(Circle{in.player.pos, 5.0F})) {
            const vec2f away = normal(vec2f{registry_.get<Body>(sorted_[number]).pos.now} - in.player.pos);
            registry_.get<Foe>(sorted_[number]).knock += away * 14.0F / kindOf(registry_.get<Foe>(sorted_[number]).kind).weight;
        }
    }
}

void Fight::bury(f32 dt) {
    for (auto [entity, body, foe, dying] : registry_.view<Body, Foe, Dying>().each()) {
        dying.seconds += dt;
        const f32 sinks = dying.seconds > FALLS * 0.6F ? 1.2F * dt : 0.0F;
        body.pos.move(body.pos.now - vec3f{0.0F, 0.0F, sinks});
        foe.angle.move(foe.angle.now);
        if (dying.seconds >= FALLS) {
            registry_.destroy(entity);
        }
    }
}

void Fight::bite(f32 dt, const In& in) {
    if (!in.plays || in.is_safe) {
        return;
    }
    f32 much = 0.0F;
    for (auto [entity, foe] : registry_.view<Foe>(entt::exclude<Rising, Dying>).each()) {
        much += foe.bites ? kindOf(foe.kind).bite : 0.0F;
    }
    health_ += much > 0.0F ? -much * dt : std::min(0.01F * dt, 1.0F - health_);
    if (health_ <= 0.0F) {
        last_ = run_;
        begin(false);
        tell(Event::What::OVERRUN, {in.player.pos, 0.1F}, FIRE);
    }
}
}  // namespace showcase
