#include "Graveyard.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 BELL_HEIGHT = 1.75F;  // Of its axis, in the frame
constexpr f32 THUNDER = 0.7F;       // Seconds after the lightning
}  // namespace

Graveyard::Graveyard(const Place& place, Effects& effects) :
    dead_(place, effects),
    wisps_(place, effects),
    crows_(place),
    bell_(Assets::i().model("graveyard/bell.glb")) {
    const auto frame = std::ranges::find(place.things, Place::Role::BELL, &Place::Thing::role);
    if (frame != place.things.end()) {
        has_bell_ = true;
        bell_place_ = frame->place();
        bell_place_.position.z += BELL_HEIGHT * frame->size;
    }
    effects.load({"earth", "wisp"});
}

std::vector<std::string> Graveyard::assets() const {
    std::vector<std::string> ret{bell_.name()};
    for (const auto& names : {dead_.assets(), wisps_.assets(), crows_.assets()}) {
        ret.insert(ret.end(), names.begin(), names.end());
    }
    return ret;
}

void Graveyard::ring() {
    since_ring_ = 0.0F;
    Audio::i().play("show.bell", {.pos = vec2f{bell_place_.position}});
    dead_.call(vec2f{bell_place_.position});
}

void Graveyard::act(Act what, Params& /*params*/) {
    if (what == Act::BELL) {
        ring();
    } else if (what == Act::FLASH) {
        since_flash_ = 0.0F;
    }
}

void Graveyard::perform(Params& /*params*/) {
    if (!dead_.awake()) {
        ring();
    }
}

f32 Graveyard::flash() const {
    const auto stroke = [this](f32 at, f32 bright) {
        const f32 since = since_flash_ - at;
        return since >= 0.0F ? bright * std::exp(-since / 0.07F) : 0.0F;
    };
    return stroke(0.0F, 0.7F) + stroke(0.22F, 1.0F);
}

void Graveyard::stepMusic(f32 dt, Params::Sound& params) {
    const bool dances = dead_.dancing() > 0;
    turns_music_ = turns_music_ || dances != has_danced_;
    has_danced_ = dances;
    if (turns_music_) {
        const f32 goal = dances ? 1.0F : 0.0F;
        const f32 now = params.danger.get();
        std::ignore = params.danger.set(now + std::clamp(goal - now, -dt / 3.0F, dt / 1.5F));
        turns_music_ = params.danger.get() != goal;
    }
}

void Graveyard::step(f32 dt, vec2f player, f32 radius, Params& params) {
    if (!wind_) {
        wind_ = Audio::i().start("show.night");
    }
    dead_.step(dt, {.pos = player, .radius = radius}, params.dead);
    wisps_.step(dt, player, params.night);
    crows_.step(dt, player);
    stepMusic(dt, params.sound);

    since_ring_ += dt;
    swing_.move(0.7F * std::exp(-since_ring_ / 1.7F) * std::sin(since_ring_ * 2.0F * std::numbers::pi_v<f32> / 1.25F));
    const bool was_silent = since_flash_ < THUNDER;
    since_flash_ += dt;
    if (was_silent && since_flash_ >= THUNDER) {
        Audio::i().play("show.thunder");
        crows_.scare();
    }
}

void Graveyard::show(SceneView& view, vec2f /*player*/, Params& params) const {
    dead_.show(view, params.dead);
    wisps_.show(view, params.night);
    crows_.show(view);
    if (has_bell_) {
        const auto place = [this](f32 angle) {
            cook::Transform ret = bell_place_;
            ret.rotation = ret.rotation * glm::angleAxis(angle, vec3f{1, 0, 0});
            return ret;
        };
        Moving<cook::Transform> swings{place(swing_.before)};
        swings.now = place(swing_.now);
        view.models.push_back({.model = bell_, .place = swings});
    }
    // For a moment it is stronger than the moon, and all shadows are on the other side.
    if (const f32 power = params.night.lightning.get() * flash(); power > view.day.sun_power) {
        view.day.sun_dir = {-0.75F, 0.3F, 0.8F};
        view.day.sun_color = Color{"#d8e4ff"};
        view.day.sun_power = power;
        view.day.sky_power += 0.1F * power;
    }
}

void Graveyard::tell(lua::TableWriter& w) const {
    w.put("up", dead_.up());
    w.put("graves", dead_.graves());
}
}  // namespace showcase
