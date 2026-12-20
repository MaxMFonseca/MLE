#include "Swarm.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
// Parts that entities of the fight get here
struct Anim {
    AnimPlayer player;
};
struct Trail {
    EffectHnd effect;
};

constexpr f32 WAVE_RADIUS = 6.0F;
constexpr f32 WAVE_SECONDS = 0.5F;
constexpr f32 CORE = 0.3F;  // How bright what is seen of a lamp is. With more, all of them look white.

quat turned(f32 angle) {
    return glm::angleAxis(angle, vec3f{0, 0, 1});
}
}  // namespace

Swarm::Swarm(const Place& place, Effects& effects) :
    effects_(&effects),
    fight_(place),
    ball_(Assets::i().model("exhibits/lamp.glb")) {
    const auto look = [](const char* model, const std::string& clips, const char* runs, f32 size, f32 feet) {
        const auto clip = [&clips](const char* name) { return Assets::i().clip(clips + "#" + name); };
        return Look{.model = Assets::i().model(model),
                    .rises = clip("spawn"),
                    .runs = clip(runs),
                    .bites = Assets::i().clip(std::string{model} + "#attack"),
                    .falls = clip("death"),
                    .size = size,
                    .feet = feet};
    };
    looks_ = {look("characters/spider.glb", "characters/spider.glb", "run", 0.75F, 3.4F),
              look("characters/skeleton.glb", "characters/clips.glb", "run", 1.0F, 2.4F),
              look("characters/brute.glb", "characters/brute.glb", "walk", 1.0F, 1.4F)};
    effects.load({"fireball", "bolt", "burst", "pop"});
}

std::vector<std::string> Swarm::assets() const {
    std::vector<std::string> ret{ball_.name()};
    for (const Look& look : looks_) {
        for (const auto& name : {look.model.name(), look.rises.name(), look.runs.name(), look.bites.name(), look.falls.name()}) {
            ret.push_back(name);
        }
    }
    return ret;
}

void Swarm::begin(bool is_to_look_at) {
    has_played_ = !is_to_look_at;
    fight_.begin(is_to_look_at);
}

void Swarm::touch(const Hand& hand) {
    plays_ = hand.plays;
    if (plays_ && !has_played_) {
        begin(false);
    }
}

void Swarm::act(Act what, Params& /*params*/) {
    if (what == Act::AGAIN) {
        begin(false);
    }
}

void Swarm::perform(Params& /*params*/) {
    begin(true);
}

void Swarm::step(f32 dt, vec2f player, f32 radius, Params& params) {
    const auto& ours = params.swarm;
    const auto begin = std::chrono::steady_clock::now();
    fight_.step(dt,
                {.player = {.pos = player, .radius = radius}, .most = ours.foes.get(), .pace = ours.pace.get(), .plays = plays_, .is_safe = ours.safe.get()});
    const std::chrono::duration<f32, std::milli> took = std::chrono::steady_clock::now() - begin;
    ms_ = std::lerp(ms_, took.count(), 0.05F);

    wave_.move(std::min(wave_.now + (dt / WAVE_SECONDS), 1.0F));
    playEvents(player);
    animate(dt);
    trail();
    stepMusic(dt, params.sound);
}

void Swarm::playEvents(vec2f player) {
    using What = Fight::Event::What;
    auto& audio = Audio::i();
    for (const auto& event : fight_.events()) {
        const vec2f pos{event.pos};
        switch (event.what) {
            case What::FIRE:
                audio.play("show.throw", {.pos = pos});
                break;
            case What::BOLTS:
                audio.play("show.crystal_breaks", {.pos = pos});
                break;
            case What::HIT:
                audio.play("show.hit", {.pos = pos});
                break;
            case What::KILL:
                effects_->play("pop", {.pos = event.pos, .color = event.color});
                audio.play("show.hit", {.pos = pos});
                break;
            case What::BLAST:
                effects_->play("burst", {.pos = event.pos, .color = event.color, .size = 0.7F});
                break;
            case What::GEM:
                audio.play("show.crystal_high", {.pos = pos});
                break;
            case What::LEVEL:
            case What::OVERRUN:
                wave_ = 0.0F;
                wave_at_ = player;
                effects_->play("burst", {.pos = {player, 0.8F}, .color = event.color, .size = 1.6F});
                audio.play(event.what == What::LEVEL ? "show.chime" : "show.bell", {.pos = pos});
                break;
        }
    }
}

void Swarm::animate(f32 dt) {
    auto& all = fight_.registry();
    for (auto [entity, foe] : all.view<Foe>(entt::exclude<Anim>).each()) {
        all.emplace<Anim>(entity);
    }
    for (auto [entity, foe, anim] : all.view<Foe, Anim>().each()) {
        const Look& look = looks_.at(std::to_underlying(foe.kind));
        if (all.all_of<Dying>(entity)) {
            anim.player.play(look.falls, {.fade = 0.08F, .speed = 1.4F});
        } else if (all.all_of<Rising>(entity)) {
            anim.player.play(look.rises, {.fade = 0.0F});
        } else if (foe.bites) {
            anim.player.play(look.bites, {.restart = anim.player.playing(look.bites) && anim.player.done()});
        } else {
            anim.player.play(look.runs, {.speed = Fight::speedOf(foe.kind) / (look.feet * look.size)});
        }
        anim.player.advance(dt);
    }
}

void Swarm::trail() {
    auto& all = fight_.registry();
    for (auto [entity, body, shot, glow] : all.view<Body, Shot, Glow>(entt::exclude<Trail>).each()) {
        const bool is_fireball = shot.blast > 0.0F;  // Its file has its colors.
        all.emplace<Trail>(entity, effects_->start(is_fireball ? "fireball" : "bolt", {.pos = body.pos.now, .color = is_fireball ? Color::WHITE : glow.color}));
    }
    for (auto [entity, body, trail] : all.view<Body, Trail>().each()) {
        trail.effect.setPos(body.pos.now);
    }
}

void Swarm::stepMusic(f32 dt, Params::Sound& params) const {
    // The more of them there are, the louder are the drums.
    const auto* const foes = fight_.registry().storage<Foe>();
    const f32 goal = std::clamp(as<f32>(foes != nullptr ? foes->size() : 0) / 60.0F, 0.0F, 1.0F);
    const f32 now = params.danger.get();
    std::ignore = params.danger.set(now + std::clamp(goal - now, -dt / 6.0F, dt / 3.0F));
}

void Swarm::showFoes(SceneView& view) const {
    for (auto [entity, body, foe, anim] : fight_.registry().view<const Body, const Foe, const Anim>().each()) {
        const Look& look = looks_.at(std::to_underlying(foe.kind));
        const auto place = [&](const vec3f& pos, f32 angle) { return cook::Transform{.position = pos, .rotation = turned(angle), .scale = vec3f{look.size}}; };
        Moving<cook::Transform> moves{place(body.pos.before, foe.angle.before)};
        moves.now = place(body.pos.now, foe.angle.now);
        view.models.push_back({.model = look.model, .place = moves, .anim = anim.player, .occluder = OCCLUDER_NONE});
    }
}

void Swarm::showLamps(SceneView& view, Params::Swarm& params) const {
    const f32 light = params.light.get();
    const auto& all = fight_.registry();
    for (auto [entity, body, glow] : all.view<const Body, const Glow>().each()) {
        const Shot* const shot = all.try_get<Shot>(entity);
        const bool is_bolt = shot != nullptr && shot->blast <= 0.0F;
        // A bolt is long and thin.
        const quat turn = is_bolt ? turned(std::atan2(-shot->speed.x, shot->speed.y)) : quat{1, 0, 0, 0};
        const vec3f size = body.radius * (is_bolt ? vec3f{0.7F, 4.0F, 0.7F} : vec3f{1.0F});
        Moving<cook::Transform> moves{cook::Transform{.position = body.pos.before, .rotation = turn, .scale = size}};
        moves.now.position = body.pos.now;
        if (light > 0.0F) {
            view.held_lamps.push_back({.lamp = {.color = glow.color,
                                                .power = glow.power * light,
                                                .reach = glow.reach,
                                                .size = body.radius,
                                                .shadow = params.shadows.get() && all.all_of<Orb>(entity)},
                                       .held_by = as<u32>(view.models.size())});
        }
        view.models.push_back({.model = ball_, .place = moves, .occluder = OCCLUDER_NONE, .is_lamp = true});
        view.models.back().colors[0] = Color::mix(Color::BLACK, glow.color.toLinear(), CORE).toSRGB();
    }
}

void Swarm::show(SceneView& view, vec2f /*player*/, Params& params) const {
    showFoes(view);
    showLamps(view, params.swarm);
    if (wave_.now < 1.0F) {
        const f32 radius = WAVE_RADIUS * wave_.now;
        view.marks.push_back({.shape = GroundMark::Shape::RING,
                              .pos = wave_at_,
                              .size = {radius, radius * 0.8F},
                              .color = Color{"#58b4ff"}.withA(1.0F - wave_.now),
                              .is_warning = true});
    }
}

void Swarm::tell(lua::TableWriter& w) const {
    const auto& all = fight_.registry();
    const auto count = [](const auto* storage) { return storage != nullptr ? storage->size() : 0; };
    const auto& run = fight_.run();
    const auto weapons = fight_.weapons();
    w.put("foes", count(all.storage<Foe>()));
    w.put("shots", count(all.storage<Shot>()));
    w.put("lamps", count(all.storage<Glow>()));
    w.put("ms", std::round(ms_ * 100.0F) / 100.0F);
    w.put("health", std::round(fight_.health() * 100.0F) / 100.0F);
    w.put("progress", std::round(fight_.progress() * 100.0F) / 100.0F);
    w.put("level", run.level);
    w.put("kills", run.kills);
    w.put("seconds", as<u32>(run.seconds));
    w.put("fireballs", weapons.fireballs);
    w.put("orbs", weapons.orbs);
    w.put("bolts", weapons.bolts);
    w.put("last_kills", fight_.last() ? as<i32>(fight_.last()->kills) : -1);
}
}  // namespace showcase
