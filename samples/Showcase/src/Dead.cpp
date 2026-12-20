#include "Dead.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>

#include "Lantern.h"
#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"
#include "mle/game/Crowd.h"

namespace showcase {
namespace {
constexpr f32 PI = std::numbers::pi_v<f32>;
constexpr f32 RADIUS = 0.35F;
constexpr f32 SOUND = 7.0F;       // Meters per second. Slower than a real one, so everybody sees who hears it first.
constexpr f32 RING = 4.3F;        // Radius
constexpr f32 RING_SPEED = 0.5F;  // Meters per second
constexpr f32 RUN = 2.6F;         // Meters per second
constexpr f32 RUN_FEET = 2.4F;    // Of the clip
constexpr f32 WALK = 1.2F;
constexpr f32 WALK_FEET = 0.7F;
constexpr f32 DEEP = 2.0F;   // Nothing of him is seen any more.
constexpr f32 SINKS = 2.0F;  // Seconds
constexpr f64 BEATS = 6.0;   // Of the music, for the clip `dance` once

/// Characters look to -y when they are not turned.
f32 angleOf(vec2f way) {
    return std::atan2(way.x, -way.y);
}
/// All that lies between them
PathGrid pathsBetween(std::span<const Wall> walls, const Place& place) {
    vec2f low{0.0F};
    vec2f high{0.0F};
    for (const Wall& wall : walls) {
        low = glm::min(low, glm::min(wall.from, wall.to));
        high = glm::max(high, glm::max(wall.from, wall.to));
    }
    return place.paths((low + high) / 2.0F, high - low);
}
vec2f onRing(f32 angle) {
    return RING * vec2f{std::cos(angle), std::sin(angle)};
}
}  // namespace

Dead::Dead(const Place& place, Effects& effects) :
    effects_(&effects),
    middle_(place.middle),
    walls_(place.walls()),
    obstacles_(place.obstacles()),
    paths_(pathsBetween(walls_, place)),
    model_(Assets::i().model("characters/skeleton.glb")),
    lantern_(Assets::i().model("graveyard/lantern.glb")),
    rise_(Assets::i().clip("characters/clips.glb#spawn")),
    idle_(Assets::i().clip("characters/clips.glb#idle")),
    run_(Assets::i().clip("characters/clips.glb#run")),
    walk_(Assets::i().clip("characters/clips.glb#walk")),
    dance_(Assets::i().clip("characters/dance.glb#dance")) {
    for (const auto& thing : place.things) {
        if (thing.role == Place::Role::GRAVE) {
            all_.push_back({.grave = thing.pos(), .grave_angle = thing.turns * PI / 2.0F, .pos = thing.pos()});
        }
    }
}

std::vector<std::string> Dead::assets() const {
    return {model_.name(), lantern_.name(), rise_.name(), idle_.name(), run_.name(), walk_.name(), dance_.name()};
}

usize Dead::up() const {
    return as<usize>(std::ranges::count_if(all_, [](const One& one) { return one.does != Does::SLEEPS; }));
}

usize Dead::dancing() const {
    return as<usize>(std::ranges::count(all_, Does::DANCES, &One::does));
}

void Dead::call(vec2f from) {
    is_awake_ = !is_awake_;
    for (One& one : all_) {
        one.until_hears = 0.4F + (glm::distance(from, one.pos) / SOUND);
    }
}

void Dead::begin(One& one, Does does) {
    const auto go = [&](vec2f to) {
        one.corner = 0;
        if (!paths_.find(one.pos, to, RADIUS, one.way)) {
            one.way = {to};  // Something is in the way, but he is dead anyway.
        }
    };
    one.does = does;
    one.since = 0.0F;
    switch (does) {
        case Does::RISES:
            one.pos = one.grave;
            one.angle = one.grave_angle;
            one.depth = 0.0F;
            one.anim = {};
            one.anim.play(rise_, {.fade = 0.0F, .restart = true});
            [[fallthrough]];
        case Does::SINKS:
            effects_->play("earth", {.pos = {one.grave, 0.1F}});
            Audio::i().play("show.dig", {.pos = one.grave});
            break;
        case Does::COMES:
            one.on_ring = std::atan2(one.pos.y - middle_.y, one.pos.x - middle_.x);
            go(middle_ + onRing(one.on_ring));
            break;
        case Does::LEAVES:
            go(one.grave);
            break;
        case Does::SLEEPS:
        case Does::DANCES:
            break;
    }
}

void Dead::turnTo(f32 dt, One& one, f32 angle) {
    const f32 turn = std::remainder(angle - one.angle, 2.0F * PI);
    one.angle += std::clamp(turn, -7.0F * dt, 7.0F * dt);
}

bool Dead::walk(f32 dt, One& one, f32 speed) {
    const bool runs = one.does == Does::COMES;
    const f32 fast = (runs ? RUN : WALK) * speed;
    vec2f way = one.way[one.corner] - one.pos;
    while (glm::length(way) < 0.25F && one.corner + 1 < one.way.size()) {
        way = one.way[++one.corner] - one.pos;
    }
    const f32 length = glm::length(way);
    if (length < 0.1F) {
        return true;
    }
    one.move = way * std::min(fast * dt / length, 1.0F);
    turnTo(dt, one, angleOf(way));
    one.anim.play(runs ? run_ : walk_, {.fade = 0.2F, .speed = fast / (runs ? RUN_FEET : WALK_FEET)});
    // Somebody stands where he wants to go. He will not wait for ever.
    return length < 0.8F && one.since > 25.0F;
}

void Dead::dance(f32 dt, usize number, One& one, f32 speed) {
    const f32 slot = ring_ + (2.0F * PI * as<f32>(number) / as<f32>(std::max<usize>(wanted_, 1)));
    const f32 off = std::remainder(slot - one.on_ring, 2.0F * PI);
    one.on_ring += (RING_SPEED * speed * dt / RING) + std::clamp(off * 1.5F * dt, -WALK * speed * dt / RING, WALK * speed * dt / RING);
    const vec2f goal = middle_ + onRing(one.on_ring);
    one.move = (goal - one.pos) * std::min(6.0F * dt, 1.0F);
    if (std::abs(off) * RING > 0.7F) {  // He looks for his place between the others.
        turnTo(dt, one, one.on_ring + (off > 0.0F ? PI : 0.0F));
        one.anim.play(walk_, {.fade = 0.2F, .speed = (WALK + (off > 0.0F ? RING_SPEED : -RING_SPEED)) * speed / WALK_FEET});
        return;
    }
    turnTo(dt, one, angleOf(middle_ - one.pos));
    if (begins_) {
        one.anim.play(dance_, {.fade = 0.25F, .speed = speed, .restart = true});
    } else if (!one.anim.playing(dance_)) {
        one.anim.play(idle_, {.fade = 0.25F});
    }
}

void Dead::stepOne(f32 dt, usize number, One& one, f32 speed) {
    one.since += dt;
    if (one.is_called != is_awake_ || one.until_hears > 0.0F) {
        one.until_hears -= dt;
        one.is_called = one.until_hears > 0.0F ? one.is_called : is_awake_;
    }
    const bool comes = one.is_called && number < wanted_;
    one.move = {};
    switch (one.does) {
        case Does::SLEEPS:
            if (comes) {
                begin(one, Does::RISES);
            }
            break;
        case Does::RISES:
            if (one.anim.done()) {
                begin(one, comes ? Does::COMES : Does::SINKS);
            }
            break;
        case Does::COMES:
            if (!comes) {
                begin(one, Does::LEAVES);
            } else if (walk(dt, one, speed)) {
                begin(one, Does::DANCES);
            }
            break;
        case Does::DANCES:
            if (comes) {
                dance(dt, number, one, speed);
            } else {
                begin(one, Does::LEAVES);
            }
            break;
        case Does::LEAVES:
            if (comes) {
                begin(one, Does::COMES);
            } else if (walk(dt, one, speed)) {
                begin(one, Does::SINKS);
            }
            break;
        case Does::SINKS:
            turnTo(dt, one, one.grave_angle);
            one.anim.play(idle_, {.fade = 0.3F});
            one.depth = DEEP * std::pow(std::min(one.since / SINKS, 1.0F), 2.0F);
            if (one.since >= SINKS) {
                begin(one, Does::SLEEPS);
            }
            break;
    }
}

void Dead::push(const CircleBody& player) {
    bodies_.clear();
    // Bit 1 is one of them, and bit 2 all that they cannot push away.
    for (const One& one : all_) {
        const bool walks = one.does == Does::COMES || one.does == Does::DANCES || one.does == Does::LEAVES;
        bodies_.push_back({.id = bodies_.size(), .pos = one.pos, .move = one.move, .radius = RADIUS, .layers = walks ? 1U : 0U, .stops_at = walks ? 3U : 0U});
    }
    const auto add_firm = [this](CircleBody body) {
        body.id = bodies_.size();
        body.move = {};
        body.weight = std::numeric_limits<f32>::infinity();
        body.layers = 2;
        body.stops_at = 1;
        bodies_.push_back(body);
    };
    std::ranges::for_each(obstacles_, add_firm);
    add_firm(player);
    separate(bodies_, walls_);
    for (usize i = 0; i < all_.size(); ++i) {
        all_[i].pos = bodies_[i].pos;
    }
}

void Dead::step(f32 dt, const CircleBody& player, Params::Dead& params) {
    const f32 speed = params.speed.get();
    wanted_ = std::min<usize>(params.number.get(), all_.size());
    ring_ = std::remainder(ring_ + (RING_SPEED * speed * dt / RING), 2.0F * PI);
    // All of them begin at the same moment, and their own music says when that is.
    const auto& music = Audio::i().music();
    const f64 before = rounds_;
    const f64 beat = music.track() == "night" && speed == 1.0F ? music.beat() : 0.0;
    rounds_ = beat > 0.0 ? beat / BEATS : rounds_ + as<f64>(dt * speed / dance_->duration());
    begins_ = std::floor(rounds_) != std::floor(before);
    for (usize i = 0; i < all_.size(); ++i) {
        stepOne(dt, i, all_[i], speed);
    }
    push(player);
    for (One& one : all_) {
        const cook::Transform now{.position = {one.pos, -one.depth}, .rotation = glm::angleAxis(one.angle, vec3f{0, 0, 1})};
        if (one.does == Does::SLEEPS || (one.does == Does::RISES && one.since <= dt)) {
            one.place = now;  // He was never anywhere else.
        } else {
            one.place.move(now);
        }
        one.anim.advance(dt);
    }
}

void Dead::show(SceneView& view, Params::Dead& params) const {
    for (usize i = 0; i < all_.size(); ++i) {
        const One& one = all_[i];
        if (one.does == Does::SLEEPS) {
            continue;
        }
        view.models.push_back({.model = model_, .place = one.place, .anim = one.anim, .occluder = OCCLUDER_NORMAL});
        view.models.back().colors[0] = Color::fromHSVA({150.0F + (13.0F * as<f32>(i % 5)), 0.35F, 1.0F, 1.0F});
        // Every second one of them, so the light is all around the ring.
        const usize lantern = i % 2 == 0 ? i / 2 : (i / 2) + ((all_.size() + 1) / 2);
        if (lantern < params.lanterns.get()) {
            holdLantern(view, lantern_, {.power = params.power.get(), .shadow = true});
        }
    }
}
}  // namespace showcase
