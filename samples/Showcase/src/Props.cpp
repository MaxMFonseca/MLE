#include "Props.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
// The light of a flame with the size 1: as much as flame.gltf would give with its glow
const Color FIRE{"#ffb974"};
constexpr f32 FIRE_POWER = 37.0F;
constexpr f32 HAND = 2.4F;      // Meters from somebody to a fire that he can touch
constexpr f32 WAVE = 9.0F;      // Meters per second
constexpr f32 CATCHES = 0.35F;  // Seconds until a fire burns
constexpr f32 TOAST = 3.8F;     // Seconds

/// Around 1, and never the same for two fires
f32 flicker(f64 seconds, usize number, f32 much) {
    const f64 t = seconds + (as<f64>(number) * 7.3);
    return 1.0F + (much * as<f32>((0.05 * std::sin(t * 11.0)) + (0.04 * std::sin(t * 17.3)) + (0.03 * std::sin(t * 29.0))));
}

/// The stage draws these.
bool isOfStage(Place::Role role) {
    using Role = Place::Role;
    return role == Role::HOME || role == Role::HOUSE || role == Role::MILL || role == Role::LIGHTHOUSE || role == Role::CRYSTAL || role == Role::MUSHROOM ||
           role == Role::HEART;
}

/// These do something when somebody touches them.
bool isAsked(Place::Role role) {
    return role == Place::Role::HOST || role == Place::Role::BELL || role == Place::Role::HEART;
}
}  // namespace

Props::Props(const Place& place, Effects& effects) :
    effects_(&effects),
    flame_(Assets::i().model("world/flame.gltf")) {
    for (const Place::Thing& at : place.things) {
        Thing& thing = things_.emplace_back(Thing{.model = Assets::i().model(at.model.text), .at = at});
        if (!at.clip.text.empty()) {
            thing.clip = Assets::i().clip(at.clip.text);
        }
        if (!at.toast.text.empty()) {
            thing.toast = Assets::i().clip(at.toast.text);
        }
        for (const auto& [socket, model] : at.holds) {
            thing.holds.emplace(socket, Assets::i().model(model.text));
        }
    }
}

std::vector<std::string> Props::assets() const {
    std::vector<std::string> ret{flame_.name()};
    for (const Thing& thing : things_) {
        ret.push_back(thing.model.name());
        if (!thing.at.clip.text.empty()) {
            ret.push_back(thing.clip.name());
        }
        if (!thing.at.toast.text.empty()) {
            ret.push_back(thing.toast.name());
        }
        std::ranges::transform(thing.holds, std::back_inserter(ret), [](const auto& held) { return held.second.name(); });
    }
    return ret;
}

void Props::findFlames(Thing& thing) {
    if (!thing.fire.flames.empty() || !thing.model.ready()) {
        return;
    }
    const auto place = thing.at.place();
    const auto add = [&](const std::string& name) {
        const auto* socket = thing.model->socket(name);
        if (socket != nullptr) {
            thing.fire.flames.push_back(place.position + (place.rotation * (socket->transform.position * place.scale)));
        }
        return socket != nullptr;
    };
    add("flame");
    for (i32 i = 1; add(fmt::format("flame_{}", i));) {
        ++i;
    }
    for (const vec3f& flame : thing.fire.flames) {
        thing.fire.middle += flame / as<f32>(thing.fire.flames.size());
    }
    // A hollow one says where its light has to be to come out of its holes.
    const auto* const lamp = thing.model->socket("lamp");
    thing.fire.lamp =
        lamp != nullptr ? place.position + (place.rotation * (lamp->transform.position * place.scale)) : thing.fire.middle + vec3f{0.0F, 0.0F, thing.at.fire};
}

void Props::stepFire(f32 dt, Thing& thing) {
    findFlames(thing);
    Fire& fire = thing.fire;
    fire.wait = std::max(fire.wait - dt, 0.0F);
    const f32 goal = fire.on == (fire.wait <= 0.0F) ? 1.0F : 0.0F;
    const f32 step = dt / CATCHES;
    fire.strength.move(std::clamp(goal, fire.strength.now - step, fire.strength.now + step));
    if (!thing.at.embers || fire.flames.empty() || fire.strength.now < 0.5F) {
        fire.embers.reset();
    } else if (!fire.embers) {
        fire.embers = effects_->start("embers", {.pos = fire.middle + vec3f{0.0F, 0.0F, thing.at.fire + thing.lift.now}});
    }
}

void Props::step(f32 dt, f64 seconds, const Heightfield* land) {
    seconds_ = seconds;
    for (usize i = 0; i < things_.size(); ++i) {
        Thing& thing = things_[i];
        if (land != nullptr && !thing.at.floats) {
            const f32 height = land->height(thing.at.pos());
            thing.lift = stands_ ? thing.lift : Moving{height};
            thing.lift.move(height);
        }
        if (thing.at.fire > 0.0F) {
            stepFire(dt, thing);
        }
        if (thing.clip) {
            animate(dt, i, thing);
        }
    }
    stands_ = true;
}

void Props::animate(f32 dt, usize number, Thing& thing) {
    if (thing.until_toast > 0.0F) {
        thing.until_toast -= dt;
        thing.toast_left = thing.until_toast <= 0.0F ? TOAST : 0.0F;
    }
    const bool drinks = thing.toast_left > 0.0F;
    thing.toast_left -= dt;
    const bool begins = !thing.anim.playing(thing.clip) && !thing.anim.playing(thing.toast);
    thing.anim.play(drinks ? thing.toast : thing.clip, {.fade = 0.3F});
    if (begins) {
        thing.anim.advance(as<f32>(number) * 0.37F);  // Not all of them at the same time
    }
    thing.anim.advance(dt * (1.0F + (0.1F * std::sin(as<f32>(number) * 2.4F))));
}

const Props::Thing* Props::nearest(vec2f pos) const {
    const Thing* ret = nullptr;
    f32 best = HAND;
    for (const Thing& thing : things_) {
        if (thing.at.fire <= 0.0F && !isAsked(thing.at.role)) {
            continue;
        }
        if (const f32 distance = glm::distance(thing.at.pos(), pos) - thing.at.radius; distance < best) {
            best = distance;
            ret = &thing;
        }
    }
    return ret;
}

std::optional<vec3f> Props::inReach(vec2f pos) const {
    const Thing* thing = nearest(pos);
    if (thing != nullptr && isAsked(thing->at.role)) {
        return thing->at.place().position + vec3f{0.0F, 0.0F, 2.6F + thing->lift.now};
    }
    return thing != nullptr && !thing->fire.flames.empty() ? std::optional{thing->fire.middle + vec3f{0.0F, 0.0F, thing->lift.now}} : std::nullopt;
}

Props::Touched Props::touch(vec2f pos) {
    const Thing* found = nearest(pos);
    if (found == nullptr) {
        return Touched::NOTHING;
    }
    if (found->at.role == Place::Role::HOST) {
        toast();
        return Touched::HOST;
    }
    if (found->at.role == Place::Role::BELL) {
        return Touched::BELL;
    }
    if (found->at.role == Place::Role::HEART) {
        return Touched::HEART;
    }
    Fire& fire = things_[as<usize>(found - things_.data())].fire;
    fire.on = !fire.on;
    fire.wait = 0.0F;
    return Touched::FIRE;
}

void Props::toast() {
    const auto host = std::ranges::find_if(things_, [](const Thing& thing) { return thing.at.role == Place::Role::HOST; });
    if (host == things_.end()) {
        return;
    }
    for (Thing& thing : things_) {
        if (thing.toast) {
            thing.until_toast = 0.05F + (glm::distance(thing.at.pos(), host->at.pos()) / WAVE);
        }
    }
}

void Props::lightAll(bool on, vec2f pos) {
    for (Thing& thing : things_) {
        if (thing.at.fire > 0.0F && thing.fire.on != on) {
            thing.fire.on = on;
            if (!stands_) {  // Nobody has seen it before.
                thing.fire.strength = on ? 1.0F : 0.0F;
                continue;
            }
            thing.fire.wait = glm::distance(thing.at.pos(), pos) / WAVE;
        }
    }
}

void Props::showFire(const Thing& thing, SceneView& view, Params::Fires& params) const {
    const Fire& fire = thing.fire;
    if (fire.flames.empty() || (fire.strength.now <= 0.0F && fire.strength.before <= 0.0F)) {
        return;
    }
    const f32 much = params.flicker.get();
    const f32 size = thing.at.fire;
    const usize number = as<usize>(&thing - things_.data());
    for (usize i = 0; i < fire.flames.size(); ++i) {
        const auto flame = [&](f32 strength) {
            const f32 width = size * flicker(seconds_, number + (i * 3), much) * strength;
            const f32 height = size * 1.6F * flicker(seconds_ * 1.3, number + (i * 3) + 50, much) * strength;
            // It stands in the coals.
            return cook::Transform{.position = fire.flames[i] + vec3f{0.0F, 0.0F, (height * 0.6F) + thing.lift.now},
                                   .scale = glm::max(vec3f{width, width, height}, 0.001F)};
        };
        const cook::Transform now = flame(fire.strength.now);
        view.models.push_back({.model = flame_, .place = now, .is_lamp = true});
    }
    // Its light is calmer than what is seen of it, and stays in one place, so the shadows of the room do too.
    const f32 calm = flicker(seconds_, number, much * 0.66F) * fire.strength.now;
    const f32 power = thing.at.power > 0.0F ? thing.at.power : FIRE_POWER * size * size * as<f32>(fire.flames.size());
    view.lamps.push_back({.pos = fire.lamp + vec3f{0.0F, 0.0F, thing.lift.now},
                          .color = FIRE,
                          .power = power * calm * params.power.get(),
                          .reach = 30.0F,
                          .size = size,
                          .shadow = thing.at.shadow && params.shadows.get()});
}

void Props::showThing(const Thing& thing, SceneView& view, Extras& extras, Params& params) const {
    using Role = Place::Role;
    if (isOfStage(thing.at.role)) {
        return;
    }
    const bool burns = thing.at.fire > 0.0F;
    Moving<cook::Transform> place{thing.at.place()};
    place.before.position.z += thing.lift.before;
    place.now.position.z += thing.lift.now;
    const auto number = as<u32>(view.models.size());
    u32 occluder = OCCLUDER_SOLID;
    if (thing.at.small || burns) {
        occluder = OCCLUDER_NONE;
    } else if (thing.clip) {
        occluder = OCCLUDER_NORMAL;
    }
    view.models.push_back({.model = thing.model,
                           .place = place,
                           .anim = thing.anim,
                           .occluder = occluder,
                           .is_ground = thing.at.ground,
                           .holds_lamp = burns && !thing.at.hollow,
                           .only_shadow = thing.at.only_shadow});
    if (thing.at.role == Role::OUTLINED && thing.model.ready()) {
        extras.outlined.push_back({.model = thing.model, .place = place.now});
    }
    for (const auto& [name, held] : thing.holds) {
        if (const auto* socket = thing.model.ready() ? thing.model->socket(name) : nullptr; socket != nullptr) {
            view.models.push_back({.model = held, .place = socket->transform, .held_by = number, .joint = socket->joint, .occluder = OCCLUDER_NONE});
        }
    }
    if (burns) {
        showFire(thing, view, params.fires);
    }
}

void Props::show(SceneView& view, Extras& extras, Params& params) const {
    std::ranges::for_each(things_, [&](const Thing& thing) { showThing(thing, view, extras, params); });
}
}  // namespace showcase
