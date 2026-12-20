#include "Flying.h"

#include <cmath>
#include <numbers>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 TWO_PI = 2.0F * std::numbers::pi_v<f32>;

/// Something between 0 and 1 for each number, spread evenly. So the same lamp always has the same place and color.
f32 share(usize number, f32 step) {
    const f32 value = as<f32>(number + 1) * step;
    return value - std::floor(value);
}
}  // namespace

Flying::Flying() :
    ball_(Assets::i().model("exhibits/lamp.glb")) {
}

void Flying::step(f32 dt, f64 seconds, vec2f middle, vec2f reach, vec2f player, Params& params) {
    const usize before = lamps_.size();
    lamps_.resize(params.sun.lamps.get());
    for (usize i = 0; i < lamps_.size(); ++i) {
        const f64 t = (seconds * (0.1 + (0.25 * share(i, 0.381F)))) + (as<f64>(i) * 2.4);
        const vec3f pos{middle.x + (reach.x * as<f32>(std::sin(t))), middle.y + (reach.y * as<f32>(std::cos(t * 1.3))), 0.5F + (1.4F * share(i, 0.618F))};
        lamps_[i].move(pos);
        if (i >= before) {
            lamps_[i] = pos;
        }
    }
    stepHum(dt, player, params.sound);
}

void Flying::stepHum(f32 dt, vec2f player, Params::Sound& params) {
    hum_angle_ = std::remainder(hum_angle_ + (params.speed.get() * 0.1F * TWO_PI * dt), TWO_PI);
    const vec2f pos = player + (vec2f{std::cos(hum_angle_), std::sin(hum_angle_)} * params.way.get());
    hum_pos_.move({pos, 1.0F});
    if (!params.hum.get()) {
        hum_.reset();
        return;
    }
    if (!hum_) {
        hum_ = Audio::i().start("show.hum", {.pos = pos});
    }
    hum_.setPos(pos);
    hum_.setPitch(params.pitch.get());
    hum_.setGain(params.gain.get());
}

void Flying::show(SceneView& view, Params& params) const {
    const auto ball = [&](const Moving<vec3f>& pos, f32 size, const Color& color, bool is_lamp) {
        Moving<cook::Transform> place{cook::Transform{.position = pos.before, .scale = vec3f{size}}};
        place.now.position = pos.now;
        view.models.push_back({.model = ball_, .place = place, .occluder = OCCLUDER_NORMAL, .is_lamp = is_lamp});
        view.models.back().colors[0] = color;
    };
    for (usize i = 0; i < lamps_.size(); ++i) {
        const Color color = Color::fromHSVA({360.0F * share(i, 0.382F), 0.55F, 1.0F, 1.0F});
        view.lamps.push_back({.pos = lamps_[i].now, .color = color, .power = params.sun.lamp_power.get(), .reach = params.sun.lamp_reach.get()});
        ball(lamps_[i], 0.07F, color, true);
    }
    if (params.sound.hum.get()) {
        ball(hum_pos_, 0.2F, Color{"#50e0ff"}, false);
    }
}
}  // namespace showcase
