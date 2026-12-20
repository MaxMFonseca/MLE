#include "Houses.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "Clock.h"
#include "mle/assets/Assets.h"
#include "mle/utils/RNG.h"

namespace showcase {
namespace {
constexpr f32 PI = std::numbers::pi_v<f32>;
constexpr f32 LIGHTS_UP = 0.5F;  // Seconds until a window is as bright as it gets
constexpr f32 NEXT_ROOM = 0.8F;  // Seconds from one window to the next, when somebody comes home
constexpr f32 STEP_IN = 1.1F;    // Meters from the door to where nobody sees somebody any more, when the model does not say it
constexpr f32 STAIRS = 0.65F;    // Meters from the door to the first step. The stairs go up as much as ahead.
constexpr f32 SAILS = 0.7F;      // Radians per second
}  // namespace

Houses::Houses(const Place& place, Effects& effects) :
    effects_(&effects),
    sails_(Assets::i().model("island/windmill_sails.glb")) {
    RNG rng{8};
    for (const Place::Thing& thing : place.things) {
        using Role = Place::Role;
        if (thing.role != Role::HOME && thing.role != Role::HOUSE && thing.role != Role::MILL) {
            continue;
        }
        House house{.model = Assets::i().model(thing.model.text), .role = thing.role, .base = thing.place()};
        for (Windows& windows : house.windows) {
            const bool is_home = thing.role == Role::HOME;
            windows.from = rng.rngf(17.8F, is_home ? 18.6F : 19.2F);
            windows.to = is_home ? rng.rngf(21.8F, 24.0F) : rng.rngf(23.0F, 26.0F);
        }
        if (thing.role == Role::HOME) {
            homes_.push_back(all_.size());
        }
        all_.push_back(std::move(house));
    }
    effects.load({"chimney"});
}

std::vector<std::string> Houses::assets() const {
    std::vector<std::string> ret{sails_.name()};
    for (const House& house : all_) {
        ret.emplace_back(house.model.name());
    }
    return ret;
}

usize Houses::litWindows() const {
    usize ret = 0;
    for (const House& house : all_) {
        ret += as<usize>(std::ranges::count_if(house.windows, [](const Windows& windows) { return windows.light.now > 0.5F; }));
    }
    return ret;
}

void Houses::findSockets(House& house) {
    const auto find = [&house](std::string_view name) -> std::optional<vec3f> {
        const auto* const socket = house.model.ready() ? house.model->socket(name) : nullptr;
        return socket != nullptr ? std::optional{vec3f{house.base.matrix() * vec4f{socket->transform.position, 1.0F}}} : std::nullopt;
    };
    const vec3f pos = house.base.position;
    house.door = vec2f{find("door").value_or(pos + (house.base.rotation * vec3f{0.0F, -3.0F, 0.0F}))};
    const vec2f in = vec2f{pos} - house.door;
    // Straight in, and not to the middle: some doors are at a side.
    const vec2f ahead{house.base.rotation * vec3f{0.0F, 1.0F, 0.0F}};
    house.inside = find("inside").value_or(vec3f{house.door + (ahead * std::min(STEP_IN, glm::length(in))), pos.z}) - vec3f{0.0F, 0.0F, pos.z};
    house.chimney = find("chimney");
    house.sails = find("sails");
}

f32 Houses::stairs(usize home, vec2f pos) const {
    const House& house = all_[homes_[home]];
    return std::clamp(glm::distance(pos, house.door) - STAIRS, 0.0F, house.inside.z);
}

void Houses::stepSmoke(f32 hour, House& house) {
    // Somebody cooks.
    const bool burns = house.chimney && house.people > 0 && (isBetween(hour, 17.5F, 22.0F) || isBetween(hour, 5.8F, 8.0F));
    if (!burns) {
        house.smoke.reset();
        return;
    }
    const vec3f pos = *house.chimney + vec3f{0.0F, 0.0F, house.lift.now};
    if (!house.smoke) {
        house.smoke = effects_->start("chimney", {.pos = pos});
    }
    house.smoke.setPos(pos);
}

void Houses::step(f32 dt, f32 hour, const Land& land, Params::Village& params) {
    turn_.move(turn_.now + (SAILS * params.wind.get() * dt));
    if (turn_.now > 2.0F * PI) {  // Four sails look the same after a quarter, and all the more after a whole turn.
        turn_.now -= 2.0F * PI;
        turn_.before -= 2.0F * PI;
    }
    for (House& house : all_) {
        const f32 height = land.field().height(vec2f{house.base.position});
        if (!has_begun_) {
            findSockets(house);
            house.lift = height;
        }
        house.lift.move(height);
        const bool is_dark = house.role == Place::Role::HOME && house.people == 0;
        for (usize i = 0; i < house.windows.size(); ++i) {
            Windows& windows = house.windows[i];
            const bool wants = isBetween(hour, windows.from, windows.to) && !is_dark;
            windows.wait = wants ? windows.wait - dt : as<f32>(i) * NEXT_ROOM;
            const f32 goal = wants && (windows.wait <= 0.0F || !has_begun_) ? 1.0F : 0.0F;
            const f32 part = has_begun_ ? dt / LIGHTS_UP : 1.0F;
            windows.light.move(std::clamp(goal, windows.light.now - part, windows.light.now + part));
        }
        stepSmoke(hour, house);
    }
    has_begun_ = true;
}

void Houses::show(SceneView& view, Params::Village& params) const {
    for (const House& house : all_) {
        Moving<cook::Transform> place{house.base};
        place.before.position.z += house.lift.before;
        place.now.position.z += house.lift.now;
        view.models.push_back({.model = house.model, .place = place});
        for (usize i = 0; i < house.windows.size(); ++i) {
            const f32 light = house.windows[i].light.now * params.windows.get() / MOST;
            view.models.back().colors.at(i) = Color{light, light, light};
        }
        if (house.sails) {
            const auto turned = [&](f32 lift, f32 angle) {
                return cook::Transform{.position = *house.sails + vec3f{0.0F, 0.0F, lift},
                                       .rotation = house.base.rotation * glm::angleAxis(angle, vec3f{0, 1, 0}),
                                       .scale = house.base.scale};
            };
            Moving<cook::Transform> sails{turned(house.lift.before, turn_.before)};
            sails.now = turned(house.lift.now, turn_.now);
            view.models.push_back({.model = sails_, .place = sails, .occluder = OCCLUDER_NONE});
        }
    }
}
}  // namespace showcase
