#include "Island.h"

#include <algorithm>
#include <cmath>

#include "Clock.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 DUSK = 17.6F;  // The hours of the two buttons
constexpr f32 DAWN = 5.9F;
constexpr f32 HAZE = 0.012F;       // In the evening, so the beams of the lighthouse are seen
constexpr vec2f NEW_LAND{4, -25};  // The middle of what comes out of the sea when nobody plays
}  // namespace

Island::Island(const Place& place, Effects& effects) :
    land_(place),
    woods_(place),
    houses_(place, effects),
    villagers_(place),
    lighthouse_(place) {
    const auto church = std::ranges::find(place.things, "island/church.glb", [](const Place::Thing& thing) { return thing.model.text; });
    church_ = church != place.things.end() ? church->pos() : vec2f{0.0F};
}

std::vector<std::string> Island::assets() const {
    std::vector<std::string> ret;
    for (const auto& names : {woods_.assets(), houses_.assets(), villagers_.assets(), boats_.assets(), gulls_.assets(), lighthouse_.assets()}) {
        ret.insert(ret.end(), names.begin(), names.end());
    }
    return ret;
}

void Island::act(Act what, Params& params) {
    if (what == Act::RESTORE) {
        land_.restore();
    } else if (what == Act::DUSK || what == Act::DAWN) {
        std::ignore = params.sun.hour.set(what == Act::DUSK ? DUSK : DAWN);
    }
}

void Island::perform(Params& /*params*/) {
    performs_ = 0.0F;
}

void Island::stepPerformance(f32 dt) {
    if (!performs_) {
        return;
    }
    const f32 before = *performs_;
    *performs_ += dt;
    const f32 now = *performs_;
    if (now > 1.5F && now < 5.5F) {
        const f32 part = (now - 1.5F) / 4.0F;
        const vec2f at = NEW_LAND + (2.2F * vec2f{std::cos(part * 12.0F), std::sin(part * 12.0F)});
        land_.pull(at, 5.0F, 2.1F * dt);
    }
    if (before < 24.0F && now >= 24.0F) {
        land_.restore();
        performs_.reset();
    }
}

void Island::stepSounds(f32 dt, f32 hour, vec2f player) {
    if (!waves_) {
        waves_ = Audio::i().start("show.sea");
        crickets_ = Audio::i().start("show.crickets");
    }
    // Loud at the beach, and quiet between the houses
    const f32 inside = 1.0F - std::clamp(glm::length(player / vec2f{20.0F, 17.0F}), 0.0F, 1.0F);
    waves_.setGain(1.0F - (0.55F * std::min(inside * 2.0F, 1.0F)));
    const f32 goal = isBetween(hour, 18.3F, 5.6F) ? 1.0F : 0.0F;
    evening_ = hour_ < 0.0F ? goal : std::clamp(goal, evening_ - (dt / 6.0F), evening_ + (dt / 6.0F));
    crickets_.setGain(evening_);
    const bool rings = (hour_ < 18.0F && hour >= 18.0F) || (hour_ < 6.0F && hour >= 6.0F);
    if (hour_ >= 0.0F && rings && hour - hour_ < 1.0F) {
        Audio::i().play("show.church", {.pos = church_});
    }
    hour_ = hour;
}

void Island::step(f32 dt, vec2f player, f32 radius, Params& params) {
    const f32 hour = params.sun.hour.get();
    seconds_ += as<f64>(dt);
    brush_.touch(hand_);
    brush_.step(dt, land_, params.land);
    stepPerformance(dt);
    land_.step(dt, params.land);
    woods_.step(dt, land_, params.land);
    houses_.step(dt, hour, land_, params.village);
    villagers_.step(dt, hour, land_, woods_, houses_, {.pos = player, .radius = radius}, params.village);
    boats_.step(dt, seconds_, hour, land_, params.village);
    gulls_.step(dt, hour, land_, params.village);
    lighthouse_.step(dt, hour, land_, params.village);
    stepSounds(dt, hour, player);
    if (const bool burn = isBetween(hour, 17.9F, 6.2F); fires_ != burn) {
        fires_ = burn;
        fires_turn_ = burn;
    }
}

void Island::tell(lua::TableWriter& w) const {
    w.put("trees", woods_.trees());
    w.put("pieces", land_.pieces());
    w.put("out", villagers_.outside());
    w.put("home", villagers_.inside());
}

void Island::show(SceneView& view, vec2f /*player*/, Params& params) const {
    view.fog.haze += HAZE * lighthouse_.light();
    sky_.show(view);
    land_.show(view);
    woods_.show(view);
    houses_.show(view, params.village);
    villagers_.show(view);
    boats_.show(view);
    gulls_.show(view);
    lighthouse_.show(view, params.village);
    brush_.show(view);
}
}  // namespace showcase
