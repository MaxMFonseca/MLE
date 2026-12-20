#include "Wisps.h"

#include <algorithm>
#include <cmath>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 SHY = 3.5F;  // Meters that they want to have to somebody
constexpr f32 FASTEST = 9.0F;
constexpr f32 SIZE = 0.06F;

/// Something between 0 and 1 for each number, spread evenly
f32 share(usize number, f32 step) {
    const f32 value = as<f32>(number + 1) * step;
    return value - std::floor(value);
}
}  // namespace

Wisps::Wisps(const Place& place, Effects& effects) :
    effects_(&effects),
    middle_(place.middle),
    reach_(place.reach),
    ball_(Assets::i().model("exhibits/lamp.glb")) {
}

std::vector<std::string> Wisps::assets() const {
    return {ball_.name()};
}

vec3f Wisps::wayOf(usize number, f32 seconds) const {
    const f32 turn = as<f32>(number) * 2.4F;
    const f32 t = (seconds * (0.07F + (0.06F * share(number, 0.381F)))) + turn;
    return {middle_.x + (reach_.x * std::sin(t)), middle_.y + (reach_.y * std::cos((t * 1.37F) + turn)),
            0.75F + (0.3F * std::sin((seconds * 1.1F) + turn)) + (0.2F * std::sin((seconds * 2.7F) + turn))};
}

void Wisps::step(f32 dt, vec2f player, Params::Night& params) {
    const Color color = params.wisp_color.get();
    if (color != color_) {
        color_ = color;
        std::ranges::for_each(all_, [](One& one) { one.trail.reset(); });
    }
    const usize before = all_.size();
    all_.resize(params.wisps.get());
    for (usize i = 0; i < all_.size(); ++i) {
        One& one = all_[i];
        one.seconds += dt * params.wisp_speed.get();
        const vec3f goal = wayOf(i, one.seconds);
        if (i >= before) {
            one.pos = goal;
        }
        const vec2f away = vec2f{one.pos.now} - player;
        const f32 distance = glm::length(away);
        const vec2f flees = distance < SHY ? away * (45.0F * (SHY - distance) / (SHY * std::max(distance, 0.1F))) : vec2f{0.0F};
        // It wants back to its way, but not as much as it wants to get away.
        const vec3f back = goal - one.pos.now;
        const vec3f wants = back * (3.0F * std::min(1.0F, 2.0F / std::max(glm::length(back), 1e-3F)));
        one.speed += (wants - (one.speed * 3.0F) + vec3f{flees, 0.0F}) * dt;
        one.speed *= std::min(1.0F, FASTEST / std::max(glm::length(one.speed), 1e-3F));
        one.pos.move(one.pos.now + (one.speed * dt));
        if (!one.trail) {
            one.trail = effects_->start("wisp", {.pos = one.pos.now, .color = color});
        }
        one.trail.setPos(one.pos.now);
    }
}

void Wisps::show(SceneView& view, Params::Night& params) const {
    const Color color = params.wisp_color.get();
    for (const One& one : all_) {
        Moving<cook::Transform> place{cook::Transform{.position = one.pos.before, .scale = vec3f{SIZE}}};
        place.now.position = one.pos.now;
        view.held_lamps.push_back({.lamp = {.color = color, .power = params.wisp_power.get(), .reach = 7.0F, .size = SIZE, .shadow = params.wisp_shadows.get()},
                                   .held_by = as<u32>(view.models.size())});
        view.models.push_back({.model = ball_, .place = place, .is_lamp = true});
        view.models.back().colors[0] = color;
    }
}
}  // namespace showcase
