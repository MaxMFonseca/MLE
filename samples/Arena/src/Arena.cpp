#include "Arena.h"

#include <algorithm>

#include "mle/client/Client.h"
#include "mle/render/Renderer.h"

namespace arena {
namespace {
const TopDownCamera::CI VIEW{
    .pitch = 1.0F,
    .distance = 17.0F,
    .fov = 0.72F,
    .look_ahead = 1.0F,
    .shake_size = 0.25F,
    .shake_time = 0.35F,
    .limits = Rectf{-3.0F, -0.8F, 6.0F, 2.3F},
};
}  // namespace

Arena::Arena() :
    files_(readFiles()),
    seed_(RNG{}.next()),
    view_(VIEW) {
}

Result Arena::readFiles() {
    const auto rules_r = Client::i().lua().require("rules");
    const auto room_r = Client::i().lua().require("room");
    if (!rules_r || !room_r) {
        return Result::LUA_ERROR;  // The log says why.
    }
    auto rules = lua::read<Rules>(*rules_r, "rules");
    auto room = lua::read<Room>(*room_r, "room");
    if (!rules || !room) {
        return Result::LUA_ERROR;
    }
    rules_ = std::move(*rules);
    room_ = std::move(*room);
    return Result::OK;
}

Result Arena::load(Loading& loading) {
    if (isError(files_)) {
        return files_;
    }
    std::vector<std::string> names{flame_.name()};
    const auto add = [&](const Kind& kind) {
        names.push_back(kind.model.name());
        if (kind.weapon) {
            names.push_back(kind.weapon->name());
        }
        std::ranges::transform(kind.clips, std::back_inserter(names), [](const auto& clip) { return clip.second.name(); });
    };
    add(rules_.player);
    std::ranges::for_each(rules_.enemies, add);
    std::ranges::transform(room_.things, std::back_inserter(names), [](const auto& thing) { return thing.model.name(); });
    loading.wait(Assets::i().group(names));
    return Result::OK;
}

Result Arena::start() {
    if (const Result r = Input::i().load("input"); isError(r)) {
        return r;
    }
    keys_ = Input::i().pushContext("arena");
    begin();
    hud_ = UI::i().open("hud");
    return Result::OK;
}

void Arena::begin() {
    fight_ = std::make_unique<Fight>(rules_, room_, ++seed_);
    view_.jump();
    view_.follow({fight_->player().pos, 0.0F});
    view_.update(0.0F);
    camera_ = view_.camera();
    tellHud();
}

void Arena::reload(const std::vector<std::string>& files) {
    if ((std::ranges::contains(files, "rules.lua") || std::ranges::contains(files, "room.lua")) && !isError(readFiles())) {
        begin();
    }
}

Order Arena::order() const {
    auto& input = Input::i();
    // The place on the ground below the cursor
    const Ray3f ray = camera_.now.ray(input.cursor().pos, vec2f{Renderer::i().window().size});
    const vec2f aim{ray.at(ray.direction().z < -0.01F ? -ray.origin().z / ray.direction().z : 0.0F)};
    const auto& attack = input.action("arena.attack");
    return {.move = input.action("arena.move").axis, .aim = aim, .attack = attack.down || attack.pressed(), .dash = input.action("arena.dash").pressed()};
}

void Arena::simulate(const Step& step) {
    if (Input::i().action("arena.quit").pressed()) {
        Client::i().requestStop();
    }
    if (!fight_->player().alive() && Input::i().action("arena.again").pressed()) {
        begin();
    }
    seconds_ = step.time;
    fight_->step(order());
    const vec2f screen{Renderer::i().window().size};
    view_.follow({fight_->player().pos, 0.0F});
    view_.lookAhead((Input::i().cursor().pos / screen * 2.0F) - 1.0F);
    view_.shake(fight_->shake());
    view_.update(step.dt);
    camera_.move(view_.camera());
    tellHud();
}

void Arena::tellHud() const {
    auto& ui = UI::i();
    const Fighter& player = fight_->player();
    ui.set("health", player.health / player.kind->health);
    ui.set("dash", fight_->dashPause() / Fight::DASH_PAUSE);
    ui.set("wave", fight_->wave());
    ui.set("left", fight_->left());
    ui.set("kills", fight_->kills());
    ui.set("dead", !player.alive());
}

void Arena::show(const Fighter& who, SceneView& view) const {
    const auto holder = as<u32>(view.models.size());
    view.models.push_back({.model = who.kind->model, .place = who.place, .anim = who.anim, .occluder = OCCLUDER_NORMAL});
    const auto& weapon = who.kind->weapon;
    const auto* hand = who.kind->model->socket("right_hand");
    if (weapon && hand != nullptr) {
        view.models.push_back({.model = *weapon, .place = hand->transform, .held_by = holder, .joint = hand->joint, .occluder = OCCLUDER_NONE});
    }
}

void Arena::draw(FramePacket& packet) {
    auto& view = packet.reuse<SceneView>();
    view.models.clear();
    view.lights.clear();
    view.camera = camera_;
    room_.show(view, flame_, seconds_);
    show(fight_->player(), view);
    std::ranges::for_each(fight_->enemies(), [&](const Fighter& enemy) { show(enemy, view); });
    // Night: hardly any light but that of the fires.
    view.day = {.sun_power = 0.0F, .sky_color = Color{"#5070b0"}, .sky_power = 0.03F, .ground_color = Color{"#5070b0"}, .ground_power = 0.004F};
    view.exposure = 3.2F;
    view.heights = {0.0F, 4.0F};
    packet.draw(scene_, PassPlace::BEFORE_UI);
    packet.moving = true;
}
}  // namespace arena
