#include "Player.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "Lantern.h"
#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 WALK = 4.6F;   // Meters per second
constexpr f32 FEET = 3.2F;   // Of the clip `run`
constexpr f32 DASH = 12.0F;  // Meters per second
constexpr f32 DASH_SECONDS = 0.28F;
constexpr f32 TURN = 0.04F;  // Seconds in which he makes half of a turn
constexpr f32 WADES = -0.7F;  // He never stands deeper in the water than this.
}  // namespace

Player::Player(Effects& effects) :
    effects_(&effects),
    model_(Assets::i().model("characters/player.glb")),
    idle_(Assets::i().clip("characters/player.glb#idle")),
    run_(Assets::i().clip("characters/player.glb#run")),
    dash_(Assets::i().clip("characters/player.glb#dash")) {
}

std::vector<std::string> Player::assets() const {
    std::vector<std::string> ret{model_.name(), idle_.name(), run_.name(), dash_.name()};
    if (lantern_) {
        ret.push_back(lantern_.name());
    }
    return ret;
}

cook::Transform Player::now() const {
    return {.position = {pos_, height_}, .rotation = glm::angleAxis(angle_, vec3f{0, 0, 1})};
}

void Player::put(vec2f pos, f32 angle, f32 height) {
    pos_ = pos;
    height_ = height;
    angle_ = angle;
    dust_.reset();
    place_ = now();
}

vec2f Player::dryWay(const Heightfield& land, vec2f to) const {
    const f32 now = land.height(pos_);
    const auto can = [&](vec2f there) { return land.height(there) >= std::min(WADES, now); };
    for (const vec2f there : {to, vec2f{to.x, pos_.y}, vec2f{pos_.x, to.y}}) {
        if (can(there)) {
            return there;
        }
    }
    return pos_;
}

void Player::step(f32 dt, vec2f way, bool dashes, const Ground& ground) {
    if (dashes && dash_left_ <= 0.0F) {
        dash_left_ = DASH_SECONDS;
        dust_ = effects_->start("dash", {.pos = {pos_, height_ + 0.2F}});
    }
    const bool is_dashing = dash_left_ > 0.0F;
    if (is_dashing) {
        dash_left_ -= dt;
        way = vec2f{std::sin(angle_), -std::cos(angle_)} * (DASH / WALK);
    } else {
        dust_.reset();
    }

    bodies_.assign(ground.obstacles.begin(), ground.obstacles.end());
    bodies_.push_back({.id = 0, .pos = pos_, .move = way * WALK * dt, .radius = RADIUS});
    separate(bodies_, ground.walls);
    pos_ = ground.land != nullptr ? dryWay(*ground.land, bodies_.back().pos) : bodies_.back().pos;
    height_ = ground.land != nullptr ? std::max(ground.land->height(pos_), WADES) : ground.place.heightAt(pos_);
    const f32 speed = glm::length(way);
    if (speed > 0.05F) {
        const f32 turn = std::remainder(std::atan2(way.x, -way.y) - angle_, 2.0F * std::numbers::pi_v<f32>);
        angle_ += turn * (1.0F - std::exp2(-dt / TURN));
    }
    place_.move(now());
    dust_.setPos({pos_, height_ + 0.2F});
    animate(dt, speed, is_dashing);
}

void Player::animate(f32 dt, f32 speed, bool dashes) {
    if (dashes) {
        anim_.play(dash_, {.fade = 0.05F});
    } else if (speed > 0.05F) {
        anim_.play(run_, {.speed = speed * WALK / FEET});
    } else {
        anim_.play(idle_);
    }
    anim_.advance(dt, [this](const cook::ClipInfo::Event& event) {
        if (event.name == "step") {
            Audio::i().play("show.step", {.pos = pos_});
        }
    });
}

void Player::show(SceneView& view) const {
    view.models.push_back({.model = model_, .place = place_, .anim = anim_, .occluder = OCCLUDER_NORMAL});
    if (lantern_) {
        holdLantern(view, lantern_, {});
    }
}
}  // namespace showcase
