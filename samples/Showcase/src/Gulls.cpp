#include "Gulls.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "Clock.h"
#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 PI = std::numbers::pi_v<f32>;
constexpr f32 LANDS = 3.5F;   // Seconds from the sky to the ground
constexpr f32 FLAPS = 3.2F;   // Times per second
constexpr f32 GLIDES = 5.0F;  // Seconds from one time that it flaps to the next
}  // namespace

Gulls::Gulls() :
    sits_(Assets::i().model("island/gull_sit.glb")),
    up_(Assets::i().model("island/gull_up.glb")),
    flat_(Assets::i().model("island/gull_flat.glb")),
    down_(Assets::i().model("island/gull_down.glb")) {
}

std::vector<std::string> Gulls::assets() const {
    return {sits_.name(), up_.name(), flat_.name(), down_.name()};
}

void Gulls::add() {
    const auto around = [this](f32 from, f32 to) {
        const f32 angle = rng_.rngf(0.0F, 2.0F * PI);
        return rng_.rngf(from, to) * vec2f{std::cos(angle), std::sin(angle)};
    };
    all_.push_back({.center = around(4.0F, 18.0F),
                    .radius = rng_.rngf(4.0F, 9.0F),
                    .height = rng_.rngf(7.5F, 12.0F),
                    .speed = rng_.rngf(3.8F, 5.5F) * (rng_.maybe() ? 1.0F : -1.0F),
                    .angle = rng_.rngf(0.0F, 2.0F * PI),
                    .seat = around(17.0F, 23.0F),
                    .tired = rng_.rngf(0.0F, 6.0F),
                    .beats = rng_.rngf(0.0F, 10.0F),
                    .until_call = rng_.rngf(2.0F, 30.0F)});
}

void Gulls::step(f32 dt, f32 hour, const Land& land, Params::Village& params) {
    const usize count = params.gulls.get();
    all_.resize(std::min(all_.size(), count));
    const usize old = all_.size();
    while (all_.size() < count) {
        add();
    }
    const bool is_night = isBetween(hour, 18.6F, 5.6F);
    since_dusk_ = is_night ? since_dusk_ + dt : 0.0F;
    since_dawn_ = is_night ? 0.0F : since_dawn_ + dt;
    for (usize i = 0; i < all_.size(); ++i) {
        One& one = all_[i];
        const f32 goal = is_night ? as<f32>(since_dusk_ > one.tired) : as<f32>(since_dawn_ <= one.tired);
        one.sits = i >= old ? goal : std::clamp(goal, one.sits - (dt / LANDS), one.sits + (dt / LANDS));
        one.angle += one.speed / one.radius * dt;
        one.beats += dt;
        const vec2f way{std::cos(one.angle), std::sin(one.angle)};
        const vec3f flies{one.center + (way * one.radius), one.height + (0.5F * std::sin(one.beats * 0.6F))};
        const vec3f sits{one.seat, std::max(land.field().height(one.seat), -0.04F)};
        const f32 part = one.sits * one.sits * (3.0F - (2.0F * one.sits));
        const vec3f pos = glm::mix(flies, sits, part);
        // Where it flies, and not where its circle goes, so it does not land backwards.
        const vec3f moves = i >= old ? vec3f{-way.y, way.x, 0.0F} * one.speed : pos - one.place.now.position;
        f32 angle = std::atan2(moves.x, -moves.y);
        if (one.sits >= 1.0F) {
            angle = one.tired;
        }
        const f32 leans = std::copysign(0.35F, one.speed) * (1.0F - part);
        const cook::Transform now{.position = pos, .rotation = glm::angleAxis(angle, vec3f{0, 0, 1}) * glm::angleAxis(-leans, vec3f{0, 1, 0})};
        if (i >= old) {
            one.place = now;
        } else {
            one.place.move(now);
        }
        one.until_call -= dt;
        if (one.until_call <= 0.0F) {
            one.until_call = rng_.rngf(12.0F, 40.0F);
            if (one.sits <= 0.0F) {
                Audio::i().play("show.gull", {.pos = vec2f{pos}});
            }
        }
    }
}

void Gulls::show(SceneView& view) const {
    for (const One& one : all_) {
        const f32 since = std::fmod(one.beats, GLIDES);
        const bool flaps = since < 1.6F || (one.sits > 0.0F && one.sits < 1.0F);
        const f32 beat = std::fmod(one.beats * FLAPS, 1.0F) * 4.0F;
        const ModelHnd* model = &flat_;
        if (one.sits >= 1.0F) {
            model = &sits_;
        } else if (flaps && beat < 1.0F) {
            model = &up_;
        } else if (flaps && beat >= 2.0F && beat < 3.0F) {
            model = &down_;
        }
        view.models.push_back({.model = *model, .place = one.place, .occluder = OCCLUDER_NONE});
    }
}
}  // namespace showcase
