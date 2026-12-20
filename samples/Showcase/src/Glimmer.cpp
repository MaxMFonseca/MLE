#include "Glimmer.h"

#include <algorithm>
#include <cmath>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 SHY = 2.6F;  // Mushrooms go dark when somebody is closer than this, in meters.
constexpr f32 FLY_SHY = 2.2F;
constexpr f32 GOES = 0.12F;     // Seconds until half of the light is gone
constexpr f32 COMES = 0.55F;    // And until half of it is back
constexpr f32 BALL = 0.028F;    // Radius of a firefly
constexpr f32 MUSHROOM = 0.9F;  // Light of a group of mushrooms
constexpr f32 FLY = 0.12F;
constexpr Color YELLOW{0.85F, 1.0F, 0.45F};

/// Always the same numbers from 0 to 1, but in no order that somebody could see
f32 share(usize number, f32 more) {
    const f32 all = (as<f32>(number) * 0.618034F) + more;
    return all - std::floor(all);
}
}  // namespace

Glimmer::Glimmer(const Place& place, const Heightfield& ground) :
    middle_(place.middle),
    reach_(place.reach),
    ball_(Assets::i().model("exhibits/lamp.glb")) {
    for (const Place::Thing& thing : place.things) {
        if (thing.role == Place::Role::MUSHROOM) {
            cook::Transform at = thing.place();
            at.position.z += ground.height(thing.pos());
            mushrooms_.push_back({.model = Assets::i().model(thing.model.text), .place = at, .color = thing.tint});
        }
    }
}

std::vector<std::string> Glimmer::assets() const {
    std::vector<std::string> ret{ball_.name()};
    std::ranges::transform(mushrooms_, std::back_inserter(ret), [](const Mushroom& one) { return one.model.name(); });
    return ret;
}

void Glimmer::Light::step(f32 dt, vec2f pos, vec2f player, f32 shy, const Heart& heart) {
    const bool is_scared = glm::distance(pos, player) < shy;
    if (is_scared) {
        joy = 1.0F;
    } else {
        joy *= std::exp(-dt / 1.2F);
    }
    const f32 wants = is_scared ? 0.0F : heart.light(pos) * (1.0F + (1.2F * joy)) + heart.flash(pos);
    now.move(now.now + ((wants - now.now) * (1.0F - std::exp2(-dt / (wants < now.now ? GOES : COMES)))));
}

vec2f Glimmer::wayOf(usize number, f32 seconds) const {
    const f32 turn = as<f32>(number) * 2.4F;
    const f32 far = 0.35F + (0.65F * std::sqrt(share(number, 0.2F)));
    const vec2f home{std::cos(turn) * reach_.x * far, std::sin(turn) * reach_.y * far};
    const f32 t = seconds * (0.25F + (0.25F * share(number, 0.4F)));
    return middle_ + home + vec2f{1.3F * std::sin(t + turn), 1.1F * std::sin((t * 1.31F) + (2.0F * turn))} +
           vec2f{0.25F * std::sin(t * 4.1F), 0.25F * std::cos(t * 3.3F)};
}

void Glimmer::step(f32 dt, const Heightfield& ground, vec2f player, const Heart& heart, Params::Cave& params) {
    for (Mushroom& one : mushrooms_) {
        one.light.step(dt, vec2f{one.place.position}, player, SHY, heart);
    }
    const usize before = flies_.size();
    flies_.resize(params.flies.get());
    for (usize i = 0; i < flies_.size(); ++i) {
        Fly& one = flies_[i];
        one.seconds += dt;
        const f32 turn = as<f32>(i) * 2.4F;
        const vec2f at = wayOf(i, one.seconds);
        const f32 above = std::max(ground.height(at), 0.0F) + 0.8F + (0.7F * share(i, 0.7F)) + (0.25F * std::sin((one.seconds * 1.3F) + turn));
        const vec3f pos{at, above};
        if (i >= before) {
            one.pos = pos;
        }
        one.pos.move(pos);
        one.light.step(dt, at, player, FLY_SHY, heart);
    }
}

void Glimmer::show(SceneView& view, Params::Cave& params) const {
    const f32 power = params.glimmer.get();
    const auto bright = [](const Color& color, f32 light) {
        return Color::mix(Color::BLACK, color.toLinear(), std::clamp(light * 0.25F, 0.0F, 1.0F)).toSRGB();
    };
    const auto glow = [&view](const Moving<vec3f>& pos, f32 size, const vec3f& light, const Moving<f32>& part) {
        Moving<GlowingLight> ret{GlowingLight{.center = pos.before, .half_width = size, .half_height = size, .intensity = light * part.before}};
        ret.now.center = pos.now;
        ret.now.intensity = light * part.now;
        view.glows.push_back(ret);
    };
    for (const Mushroom& one : mushrooms_) {
        view.models.push_back({.model = one.model, .place = one.place, .occluder = OCCLUDER_NONE, .is_lamp = true});
        view.models.back().colors[0] = bright(one.color, one.light.now.now * power);
        const f32 size = one.place.scale.x;
        glow(one.place.position + vec3f{0.0F, 0.0F, 0.55F * size}, 0.3F * size, vec3f{one.color.toLinear()} * (MUSHROOM * power * size * size), one.light.now);
    }
    for (const Fly& one : flies_) {
        if (one.light.now.now * power < 0.02F) {
            continue;
        }
        // The less light it has, the smaller it is.
        const auto place_of = [](const vec3f& pos, f32 light) {
            return cook::Transform{.position = pos, .scale = vec3f{BALL * std::clamp(2.0F * light, 0.1F, 1.0F)}};
        };
        Moving<cook::Transform> place{place_of(one.pos.before, one.light.now.before)};
        place.now = place_of(one.pos.now, one.light.now.now);
        view.models.push_back({.model = ball_, .place = place, .is_lamp = true});
        view.models.back().colors[0] = bright(YELLOW, one.light.now.now * power * 4.0F);
        glow(one.pos, BALL * 2.0F, vec3f{YELLOW.toLinear()} * (FLY * power), one.light.now);
    }
}
}  // namespace showcase
