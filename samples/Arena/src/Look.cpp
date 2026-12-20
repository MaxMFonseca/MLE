#include "Look.h"

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

#include "mle/game/GameClock.h"

namespace arena {
namespace {
constexpr f32 NUMBER_SECONDS = 0.8F;
// The light of a flame with the size 1: as much as flame.gltf would give with its glow
const Color FIRE{"#ffae62"};
constexpr f32 FIRE_POWER = 37.0F;

/// Around 1, and never the same for two fires
f32 flicker(f64 seconds, usize number) {
    const f64 t = seconds + (as<f64>(number) * 7.3);
    return as<f32>(1.0 + (0.05 * std::sin(t * 11.0)) + (0.04 * std::sin(t * 17.3)) + (0.03 * std::sin(t * 29.0)));
}

/// Players see at once who is who. The first one of a fight is as the picture says.
Color colorOf(const Seen& who) {
    static const std::array COLORS{Color{"#ffffff"}, Color{"#8fd0ff"}, Color{"#ffb070"}, Color{"#a8f090"}, Color{"#f0a0ff"}, Color{"#ffe870"}};
    return COLORS.at(who.color % COLORS.size());
}

/// Seconds in which the clip before goes over into this one
f32 fadeOf(Act act, bool is_player) {
    switch (act) {
        case Act::DASH:
        case Act::HIT:
            return 0.05F;
        case Act::ATTACK:
            return is_player ? 0.08F : AnimPlay{}.fade;
        case Act::ATTACK_2:
        case Act::DEATH:
            return 0.08F;
        default:
            return AnimPlay{}.fade;
    }
}
}  // namespace

Look::Look(const Rules& rules, const Room& room, Effects& effects) :
    flame_(Assets::i().model("world/flame.gltf")),
    effects_(&effects) {
    const auto add = [this](const Kind& kind) {
        KindLook& look = kinds_.emplace_back(Assets::i().model(kind.model.text), kind.weapon ? Assets::i().model(kind.weapon->text) : ModelHnd{});
        for (const auto& [name, clip] : kind.clips) {
            if (const auto act = enumFrom<Act>(name)) {
                look.clips.emplace(*act, Assets::i().clip(clip.text));
            }
        }
        look.reach = kind.reach;
        look.health = kind.health;
        look.width = 20.0F + (60.0F * kind.radius);
        for (const auto act : {Act::ATTACK, Act::ATTACK_2}) {
            if (const auto* moment = kind.moment(act)) {
                look.hits.emplace(act, moment->hits);
            }
        }
    };
    add(rules.player);
    std::ranges::for_each(rules.enemies, add);
    std::ranges::transform(room.things, std::back_inserter(things_),
                           [](const Room::Thing& thing) { return Thing{.model = Assets::i().model(thing.model.text), .at = thing}; });
}

AssetGroup Look::assets() const {
    std::vector<std::string> names{flame_.name()};
    for (const KindLook& kind : kinds_) {
        names.push_back(kind.model.name());
        if (kind.weapon) {
            names.push_back(kind.weapon.name());
        }
        std::ranges::transform(kind.clips, std::back_inserter(names), [](const auto& clip) { return clip.second.name(); });
    }
    std::ranges::transform(things_, std::back_inserter(names), [](const Thing& thing) { return thing.model.name(); });
    return Assets::i().group(names);
}

vec3f Look::headOf(const Body& body, const cook::Transform& place) const {
    return place.position + vec3f{0.0F, 0.0F, kinds_[body.kind].model->bounds().max().z};
}

void Look::playClips(Body& body, const Seen& who, bool is_new) const {
    const auto& clips = kinds_[who.kind].clips;
    const auto play = [&](AnimPlayer& anim, Act act, f32 speed, bool again) {
        if (const auto clip = clips.find(act); clip != clips.end()) {
            anim.play(clip->second, {.fade = is_new ? 0.0F : fadeOf(act, who.kind == 0), .speed = speed, .restart = again});
        }
    };
    const bool begins = body.acts != who.acts;
    const bool is_blow = who.kind == 0 && (who.act == Act::ATTACK || who.act == Act::ATTACK_2);
    if (!is_blow) {
        body.arms.play({}, {.fade = is_new ? 0.0F : fadeOf(who.act, who.kind == 0)});  // As quick as what comes instead
        play(body.anim, who.act, who.act_speed, begins);
        return;
    }
    // Who stands puts the whole body into the blow. The legs of somebody who runs go on.
    play(body.arms, who.act, who.act_speed, begins);
    const auto blow = clips.find(who.act);
    if (who.legs != Act::IDLE) {
        play(body.anim, who.legs, who.legs_speed, false);
    } else if (begins || is_new) {
        play(body.anim, who.act, who.act_speed, true);
    } else if (blow != clips.end() && !body.anim.playing(blow->second)) {
        play(body.anim, Act::IDLE, 1.0F, false);
    }
}

void Look::playEffects(Body& body, const Seen& who, bool is_new) {
    constexpr f32 CHEST = 1.0F;
    if (!is_new && body.hurts != who.hurts) {
        effects_->play("hit", {.pos = {who.pos, CHEST}, .color = Color{who.kind == 0 ? "#ff6040" : "#ffd8a0"}});
        if (const f32 lost = std::ceil(body.health - who.health); lost > 0.0F) {
            const vec3f above{0.0F, 0.0F, who.kind == 0 ? 0.5F : 0.0F};  // Not on the name
            numbers_.push_back({.of = who.id,
                                .pos = headOf(body, body.place.now) + above,
                                .text = fmt::format("{:.0f}", lost),
                                .color = Color{who.kind == 0 ? "#ff8070" : "#ffe9b0"}});
        }
    }
    body.hurts = who.hurts;
    body.health = who.health;
    if (who.act != Act::DASH) {
        body.dust.reset();
    } else if (body.dust) {
        body.dust.setPos({who.pos, 0.2F});
    } else {
        body.dust = effects_->start("dash", {.pos = {vec2f{body.place.before.position}, 0.2F}});
        body.dust.setPos({who.pos, 0.2F});
    }
}

void Look::step(std::span<const Seen> all) {
    for (Thing& thing : things_) {
        if (thing.at.fire <= 0.0F || thing.embers) {
            continue;
        }
        if (const auto* socket = thing.model->socket("flame")) {  // It is there when the model is.
            const auto place = thing.at.place();
            const vec3f coals = place.position + (place.rotation * socket->transform.position);
            thing.embers = effects_->start("embers", {.pos = coals + vec3f{0.0F, 0.0F, thing.at.fire}});
        }
    }
    for (Number& number : numbers_) {
        number.age += GameClock::STEP_SECONDS;
        const f32 rest = 1.0F - (number.age / NUMBER_SECONDS);
        number.pos.move(number.pos.now + vec3f{0.0F, 0.0F, 2.2F * rest * GameClock::STEP_SECONDS});  // It gets slower.
    }
    std::ranges::for_each(bodies_, [](auto& one) { one.second.is_there = false; });
    for (const Seen& who : all) {
        if (who.kind >= kinds_.size()) {
            continue;  // The other side has other rules.
        }
        const auto [found, is_new] = bodies_.try_emplace(who.id);
        Body& body = found->second;
        body.is_there = true;
        body.kind = who.kind;
        body.color = colorOf(who);
        body.opacity = std::clamp(1.0F - who.sunk, 0.0F, 1.0F);
        const cook::Transform place{.position = {who.pos, -who.sunk}, .rotation = glm::angleAxis(who.angle, vec3f{0, 0, 1})};
        body.place.move(place);
        if (is_new) {
            body.place = place;
            body.name = who.kind == 0 ? fmt::format("Player {}", who.color + 1) : std::string{};
        }
        playClips(body, who, is_new);
        const auto hits = kinds_[who.kind].hits.find(who.act);
        if (who.kind == 0 || hits == kinds_[who.kind].hits.end()) {
            body.blow = 0.0F;
        } else if (body.acts != who.acts) {
            body.blow = GameClock::STEP_SECONDS * who.act_speed / hits->second;
        } else {
            body.blow.move(body.blow.now + (GameClock::STEP_SECONDS * who.act_speed / hits->second));
        }
        body.acts = who.acts;
        playEffects(body, who, is_new);
        body.anim.advance(is_new ? 0.0F : GameClock::STEP_SECONDS);
        body.arms.advance(is_new ? 0.0F : GameClock::STEP_SECONDS);
    }
    std::erase_if(bodies_, [](const auto& one) { return !one.second.is_there; });
    std::erase_if(numbers_, [&](const Number& number) { return number.age >= NUMBER_SECONDS || !bodies_.contains(number.of); });
}

void Look::show(const Body& body, SceneView& view) const {
    const KindLook& kind = kinds_[body.kind];
    const auto holder = as<u32>(view.models.size());
    view.models.push_back({.model = kind.model, .place = body.place, .anim = body.anim, .occluder = OCCLUDER_NORMAL, .opacity = body.opacity});
    view.models.back().colors[0] = body.color;
    if (body.kind == 0) {
        view.models.back().over = body.arms;
        view.models.back().over_from = kind.model->joint("spine");
    }
    if (body.blow.now > 0.0F && body.blow.now <= 1.0F) {  // Whoever stands there gets hurt soon.
        const auto front = body.place.now.rotation * vec3f{0, -1, 0};
        Moving<vec2f> pos{vec2f{body.place.before.position}};
        pos.move(vec2f{body.place.now.position});
        view.marks.push_back({.shape = GroundMark::Shape::SECTOR,
                              .pos = pos,
                              .angle = std::atan2(front.x, -front.y),
                              .size = {kind.reach, 0.0F},
                              .sector = 2.0F * std::acos(REACH_SIDES),
                              .color = Color{"#ff5a30b0"},
                              .fill = body.blow,
                              .is_warning = true});
    }
    if (const auto* hand = kind.model->socket("right_hand"); kind.weapon && hand != nullptr) {
        view.models.push_back(
            {.model = kind.weapon, .place = hand->transform, .held_by = holder, .joint = hand->joint, .occluder = OCCLUDER_NONE, .opacity = body.opacity});
    }
}

void Look::show(SceneView& view, f64 seconds) const {
    for (const Thing& thing : things_) {
        const auto place = thing.at.place();
        view.models.push_back({.model = thing.model,
                               .place = place,
                               .occluder = thing.at.small || thing.at.fire > 0.0F ? OCCLUDER_NONE : OCCLUDER_SOLID,
                               .is_ground = thing.at.ground,
                               .holds_lamp = thing.at.fire > 0.0F});
        const auto* socket = thing.at.fire > 0.0F ? thing.model->socket("flame") : nullptr;
        if (socket == nullptr) {
            continue;
        }
        const f32 width = thing.at.fire * flicker(seconds, view.lamps.size());
        const f32 height = thing.at.fire * 1.6F * flicker(seconds * 1.3, view.lamps.size() + 50);
        // The flame stands in the coals.
        const vec3f coals = place.position + (place.rotation * socket->transform.position);
        const vec3f middle = coals + vec3f{0.0F, 0.0F, height * 0.6F};
        view.models.push_back({.model = flame_, .place = cook::Transform{.position = middle, .scale = {width, width, height}}, .is_lamp = true});
        // Its light is calmer than what is seen of it, and stays in one place, so the shadows of the room do too.
        const f32 bright = glm::mix(1.0F, width * width / (thing.at.fire * thing.at.fire), 0.33F);
        view.lamps.push_back({.pos = coals + vec3f{0.0F, 0.0F, thing.at.fire},
                              .color = FIRE,
                              .power = FIRE_POWER * thing.at.fire * thing.at.fire * bright,
                              .reach = 30.0F,
                              .size = thing.at.fire,
                              .shadow = true});
    }
    std::ranges::for_each(bodies_, [&](const auto& one) { show(one.second, view); });
}

void Look::paint(ui::Painter& painter, u64 own) const {
    for (const auto& [id, body] : bodies_) {
        const KindLook& kind = kinds_[body.kind];
        const bool is_player = body.kind == 0;
        if (id == own || body.health <= 0.0F || (!is_player && body.health >= kind.health)) {
            continue;
        }
        Moving<vec3f> head{headOf(body, body.place.before)};
        head.move(headOf(body, body.place.now));
        painter.at(head, {0.0F, -12.0F}).bar({kind.width, 5.0F}, body.health / kind.health, {.color = Color{is_player ? "#7ad080" : "#e85848"}});
        if (is_player) {
            painter.at(head, {0.0F, -28.0F}).text(body.name, {.size = 18.0F, .color = body.color, .bold = true});
        }
    }
    for (const Number& number : numbers_) {
        const f32 part = number.age / NUMBER_SECONDS;
        const f32 size = 24.0F + (14.0F * std::max(0.0F, 1.0F - (part * 5.0F)));  // It begins large.
        painter.at(number.pos, {0.0F, -30.0F})
            .text(number.text, {.size = size, .color = number.color, .outline = 2.0F, .bold = true, .opacity = 3.0F * (1.0F - part)});
    }
}
}  // namespace arena
