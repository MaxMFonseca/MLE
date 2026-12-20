#include "Boats.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "Clock.h"
#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 PI = std::numbers::pi_v<f32>;
constexpr f32 CELL = 2.0F;    // Meters
constexpr i32 CELLS = 22;     // From the middle to the end of where they sail
constexpr f32 DEEP = 0.8F;    // Meters of water that a boat needs
constexpr f32 RADIUS = 1.9F;  // Of the room that it keeps to the land
constexpr f32 SPEED = 1.5F;   // Meters per second
constexpr f32 TURN = 0.6F;    // Radians per second

/// Boats look to -y when they are not turned, like characters.
f32 angleOf(vec2f way) {
    return std::atan2(way.x, -way.y);
}
}  // namespace

Boats::Boats() :
    boat_(Assets::i().model("island/boat_sail.glb")),
    water_(vec2i{-CELLS}, vec2i{2 * CELLS}, CELL) {
}

std::vector<std::string> Boats::assets() const {
    return {boat_.name()};
}

bool Boats::isDeep(vec2f pos, const Heightfield& field) {
    const auto& [origin, cell, size] = field.info();
    const vec2f end = origin + (vec2f{size - 1U} * cell);
    const bool is_outside = pos.x < origin.x || pos.y < origin.y || pos.x > end.x || pos.y > end.y;
    return is_outside || field.height(pos) < -DEEP;
}

void Boats::choose(One& one) {
    one.since = 0.0F;
    one.corner = 0;
    for (i32 tries = 0; tries < 6; ++tries) {
        const f32 angle = rng_.rngf(0.0F, 2.0F * PI);
        const vec2f goal = rng_.rngf(20.0F, 40.0F) * vec2f{std::cos(angle), std::sin(angle)};
        if (water_.find(one.pos, goal, RADIUS, one.way)) {
            return;
        }
    }
    // It is in a pond, or in a bay that somebody has closed.
    for (i32 tries = 0; tries < 10; ++tries) {
        const f32 angle = rng_.rngf(0.0F, 2.0F * PI);
        const vec2f goal = one.pos + (rng_.rngf(3.0F, 10.0F) * vec2f{std::cos(angle), std::sin(angle)});
        if (water_.find(one.pos, goal, RADIUS, one.way)) {
            return;
        }
    }
    one.way.clear();
}

void Boats::add(const Heightfield& field) {
    One one;
    for (i32 tries = 0; tries < 50; ++tries) {
        const f32 angle = rng_.rngf(0.0F, 2.0F * PI);
        one.pos = rng_.rngf(22.0F, 34.0F) * vec2f{std::cos(angle), std::sin(angle)};
        if (isDeep(one.pos, field)) {
            break;
        }
    }
    one.angle = rng_.rngf(0.0F, 2.0F * PI);
    choose(one);
    all_.push_back(one);
}

void Boats::sail(f32 dt, One& one, const Heightfield& field) {
    one.since += dt;
    f32 speed = 0.0F;
    if (!isDeep(one.pos, field)) {
        // The ground has come up, and it slides down to where the water is.
        const vec3f normal = field.normal(one.pos);
        const vec2f down = vec2f{normal};
        const f32 steep = glm::length(down);
        const vec2f out = steep > 0.02F ? down / steep : glm::normalize(one.pos + 1e-3F);
        one.pos += out * (1.0F + (3.0F * steep)) * dt;
        one.way.clear();
    } else if (one.corner >= one.way.size()) {
        if (one.since > 1.0F) {
            choose(one);
        }
    } else {
        const vec2f way = one.way[one.corner] - one.pos;
        if (glm::length(way) < 1.5F) {
            ++one.corner;
        }
        const f32 turn = std::remainder(angleOf(way) - one.angle, 2.0F * PI);
        one.angle += std::clamp(turn, -TURN * dt, TURN * dt);
        // It only gets fast when it looks where it wants to go.
        speed = SPEED * std::clamp(1.2F - std::abs(turn), 0.15F, 1.0F);
        const vec2f ahead{std::sin(one.angle), -std::cos(one.angle)};
        speed = isDeep(one.pos + (ahead * 2.2F), field) ? speed : 0.0F;
        one.pos += ahead * one.speed * dt;
    }
    one.speed += (speed - one.speed) * std::min(dt * 1.5F, 1.0F);
}

void Boats::step(f32 dt, f64 seconds, f32 hour, const Land& land, Params::Village& params) {
    const Heightfield& field = land.field();
    const auto& changed = land.changed();
    if (changed || !has_begun_) {
        const Rectf area = has_begun_ ? *changed : Rectf{vec2f{-CELL * as<f32>(CELLS)}, vec2f{2.0F * CELL * as<f32>(CELLS)}};
        const vec2i from = water_.cellAt(area.pos());
        const vec2i to = water_.cellAt(area.max());
        for (i32 y = std::max(from.y, -CELLS); y <= std::min(to.y, CELLS - 1); ++y) {
            for (i32 x = std::max(from.x, -CELLS); x <= std::min(to.x, CELLS - 1); ++x) {
                const vec2f middle = water_.middle({x, y});
                const f32 half = CELL / 2.0F;
                const bool is_deep = isDeep(middle, field) && isDeep(middle + vec2f{half, half}, field) && isDeep(middle + vec2f{-half, half}, field) &&
                                     isDeep(middle + vec2f{half, -half}, field) && isDeep(middle - half, field);
                water_.block({x, y}, !is_deep);
            }
        }
        for (One& one : all_) {
            one.corner = one.way.size();  // Another way
        }
    }
    const usize count = params.boats.get();
    all_.resize(std::min(all_.size(), count));
    while (all_.size() < count) {
        add(field);
    }
    const f32 goal = isBetween(hour, 18.0F, 6.2F) ? 1.0F : 0.0F;
    light_ = has_begun_ ? std::clamp(goal, light_ - dt, light_ + dt) : goal;
    for (usize i = 0; i < all_.size(); ++i) {
        One& one = all_[i];
        const bool is_new = one.place.now.position == vec3f{0.0F};
        sail(dt, one, field);
        const f32 swing = as<f32>(seconds) + (as<f32>(i) * 2.3F);
        const auto turned = [](f32 angle, vec3f axis) { return glm::angleAxis(angle, axis); };
        const cook::Transform now{
            .position = {one.pos, std::max(0.05F * std::sin(swing * 1.3F), field.height(one.pos) + 0.1F)},
            .rotation = turned(one.angle, {0, 0, 1}) * turned(0.05F * std::sin(swing * 1.1F), {0, 1, 0}) * turned(0.03F * std::sin(swing * 1.7F), {1, 0, 0})};
        if (is_new) {
            one.place = now;
        } else {
            one.place.move(now);
        }
    }
    has_begun_ = true;
}

void Boats::show(SceneView& view) const {
    for (const One& one : all_) {
        const auto number = as<u32>(view.models.size());
        view.models.push_back({.model = boat_, .place = one.place, .occluder = OCCLUDER_NORMAL});
        const auto* const lamp = boat_.ready() ? boat_->socket("lamp") : nullptr;
        if (lamp != nullptr && light_ > 0.0F) {
            view.held_lamps.push_back(
                {.lamp = {.pos = lamp->transform.position, .color = Color{"#ffb868"}, .power = 3.0F * light_, .reach = 10.0F, .size = 0.12F, .shadow = false},
                 .held_by = number});
        }
    }
}
}  // namespace showcase
