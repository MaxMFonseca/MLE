#include "Crystals.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr f32 POWER = 9.0F;    // Light of one with the size 1
constexpr f32 HEARS = 8.0F;    // Meters. Farther away nobody answers.
constexpr f32 SPEED = 9.0F;    // Of the sound, in meters per second
constexpr f32 CALMS = 0.8F;    // Seconds until a third of the additional light is left
constexpr f32 STARTS = 0.06F;  // Seconds until two thirds of it are there
constexpr f32 GROWS = 0.9F;    // Seconds
constexpr f32 GRAVITY = 9.0F;
constexpr f32 WALL = 0.9F;   // Meters. What is higher is not a floor.
constexpr f32 AIMS = 0.35F;  // So far beside one the cursor still counts, in meters.
const std::array COLORS{Color{"#5cc8ff"}, Color{"#a274ff"}, Color{"#ff6ab4"}, Color{"#46f0b0"}, Color{"#ffb84a"}};

/// It gets a bit larger than it stays.
f32 growth(f32 t) {
    t = std::min(t, 1.0F);
    const f32 left = 1.0F - t;
    return 1.0F - (std::exp(-4.5F * t) * std::cos(7.5F * t) * left);
}
}  // namespace

Crystals::Crystals(const Place& place, const Heightfield& ground, Effects& effects) :
    effects_(&effects),
    kinds_{Kind{Assets::i().model("cave/crystal_A.glb"), 0.5F, 1.7F}, Kind{Assets::i().model("cave/crystal_B.glb"), 0.42F, 1.15F},
           Kind{Assets::i().model("cave/crystal_C.glb"), 0.4F, 1.3F}, Kind{Assets::i().model("cave/crystal_D.glb"), 0.4F, 2.3F},
           Kind{Assets::i().model("cave/heart.glb"), 1.75F, 4.6F}},
    shard_(Assets::i().model("cave/shard.glb")) {
    effects.load({"shatter"});
    for (const Place::Thing& thing : place.things) {
        if (thing.role != Place::Role::CRYSTAL && thing.role != Place::Role::HEART) {
            continue;
        }
        const auto kind = std::ranges::find(kinds_, thing.model.text, [](const Kind& one) { return one.model.name(); });
        if (kind == kinds_.end()) {
            MLE_E("{} is not one of the crystals", thing.model.text);
            continue;
        }
        const f32 z = ground.height(thing.pos()) + thing.at[2];
        all_.push_back({.kind = as<usize>(kind - kinds_.begin()),
                        .pos = {thing.pos(), z},
                        .turn = thing.turns * std::numbers::pi_v<f32> / 2.0F,
                        .size = thing.size,
                        .color = thing.tint,
                        .is_heart = thing.role == Place::Role::HEART,
                        .age = 100.0F});
    }
}

std::vector<std::string> Crystals::assets() const {
    std::vector<std::string> ret{shard_.name()};
    for (const Kind& kind : kinds_) {
        ret.push_back(kind.model.name());
    }
    return ret;
}

usize Crystals::grown() const {
    return as<usize>(std::ranges::count(all_, true, &One::is_grown));
}

Color Crystals::colorOf(const One& one, Params::Cave& params) const {
    const CrystalColor wanted = params.color.get();
    return wanted == CrystalColor::MIXED ? one.color : COLORS.at(std::to_underlying(wanted) - 1U);
}

bool Crystals::grow(vec2f at, const Heightfield& ground, vec2f player) {
    // Not through somebody's feet
    const vec2f away = at - player;
    const f32 distance = glm::length(away);
    if (constexpr f32 ROOM = 0.95F; distance < ROOM) {
        at = player + (distance > 0.01F ? away / distance : vec2f{0.0F, 1.0F}) * ROOM;
    }
    const bool is_floor = ground.height(at) < WALL && ground.normal(at).z > 0.8F;
    const bool is_free = std::ranges::none_of(
        all_, [&](const One& one) { return glm::distance(vec2f{one.pos}, at) < 0.15F + (0.7F * kinds_.at(one.kind).radius * one.size * size_); });
    if (!is_floor || !is_free) {
        return false;
    }
    if (grown() >= MOST) {
        breakUp(as<usize>(std::ranges::find(all_, true, &One::is_grown) - all_.begin()));  // They are sorted by their age.
    }
    all_.push_back({.kind = as<usize>(rng_.rngi(0, 3)),
                    .pos = {at, ground.height(at)},
                    .turn = rng_.rngf(0.0F, 2.0F * std::numbers::pi_v<f32>),
                    .size = rng_.rngf(0.7F, 1.15F),
                    .color = COLORS.at(as<usize>(rng_.rngi(0, as<i64>(COLORS.size()) - 1))),
                    .is_grown = true,
                    .is_touched = true,
                    .excited = 1.0F,
                    .more = 1.0F,
                    .grows = 0.0F,
                    .light = 0.0F});
    Audio::i().play("show.crystal_grows", {.pos = at});
    return true;
}

bool Crystals::shatter(const Ray3f& ray) {
    usize found = all_.size();
    f32 nearest = std::numeric_limits<f32>::infinity();
    for (usize i = 0; i < all_.size(); ++i) {
        const One& one = all_[i];
        if (one.is_heart) {
            continue;
        }
        // How far the ray goes past the line through its middle
        const f32 height = kinds_.at(one.kind).height * one.size * size_ * one.grows.now;
        for (const f32 part : {0.1F, 0.35F, 0.6F, 0.85F}) {
            const vec3f pos = one.pos + vec3f{0.0F, 0.0F, height * part};
            const f32 along = glm::dot(pos - ray.origin(), ray.direction());
            const f32 beside = glm::distance(pos, ray.at(along)) - (radiusOf(one, size_) * (1.1F - part));
            if (along > 0.0F && beside < AIMS && along + (beside * 4.0F) < nearest) {
                nearest = along + (beside * 4.0F);
                found = i;
            }
        }
    }
    if (found == all_.size()) {
        return false;
    }
    breakUp(found);
    return true;
}

void Crystals::breakUp(usize number) {
    const One one = all_[number];
    ring(number, 0.7F);
    all_.erase(all_.begin() + as<std::ptrdiff_t>(number));
    const f32 height = kinds_.at(one.kind).height * one.size * size_ * one.grows.now;
    Audio::i().play("show.crystal_breaks", {.pos = vec2f{one.pos}});
    effects_->play("shatter", {.pos = one.pos + vec3f{0.0F, 0.0F, height * 0.4F}, .color = one.color, .size = std::max(one.size * size_, 0.3F)});
    for (i32 i = 0; i < 14; ++i) {
        const f32 angle = rng_.rngf(0.0F, 2.0F * std::numbers::pi_v<f32>);
        const f32 up = rng_.rngf(0.1F, 0.9F);
        const vec3f way{std::cos(angle), std::sin(angle), 0.0F};
        const f32 size = rng_.rngf(0.16F, 0.42F) * one.size * size_;
        shards_.push_back({.place = cook::Transform{.position = one.pos + (way * 0.15F) + vec3f{0.0F, 0.0F, height * up},
                                                    .rotation = glm::angleAxis(rng_.rngf(0.0F, 6.0F), glm::normalize(way + vec3f{0.0F, 0.0F, 0.3F})),
                                                    .scale = vec3f{size}},
                           .speed = (way * rng_.rngf(1.0F, 3.4F)) + vec3f{0.0F, 0.0F, rng_.rngf(1.0F, 3.8F)},
                           .axis = glm::normalize(vec3f{-way.y, way.x, rng_.rngf(-0.5F, 0.5F)}),
                           .spin = rng_.rngf(4.0F, 13.0F),
                           .floor = one.pos.z + 0.06F,
                           .left = rng_.rngf(1.1F, 1.9F),
                           .color = one.color});
    }
}

void Crystals::ring(usize number, f32 strength) {
    const vec2f from{all_[number].pos};
    for (usize i = 0; i < all_.size(); ++i) {
        One& one = all_[i];
        const f32 distance = i == number ? 0.0F : glm::distance(vec2f{one.pos}, from);
        const f32 left = strength * (1.0F - (distance / HEARS));
        if (left > 0.05F) {
            // It may hear others already. It answers the first one, as loud as the loudest one makes it.
            const f32 until = distance / SPEED;
            one.rings_with = one.until_ring ? std::max(one.rings_with, left) : left;
            one.until_ring = std::min(one.until_ring.value_or(until), until);
        }
    }
}

void Crystals::sound(const One& one, f32 strength) const {
    // The larger one is, the lower it rings.
    const f32 height = kinds_.at(one.kind).height * one.size;
    const char* const name = one.is_heart    ? "show.crystal_heart"
                             : height > 1.6F ? "show.crystal_low"
                             : height > 1.1F ? "show.crystal_middle"
                                             : "show.crystal_high";
    Audio::i().play(name, {.pos = vec2f{one.pos}, .intensity = strength});
}

void Crystals::step(f32 dt, vec2f player, f32 radius, const Heart& heart, Lake& lake, Params::Cave& params) {
    seconds_ += dt;
    size_ = params.size.get();
    for (usize i = 0; i < all_.size(); ++i) {
        One& one = all_[i];
        const vec2f pos{one.pos};
        const bool is_touched = glm::distance(pos, player) < radiusOf(one, size_) + radius + 0.06F;
        if (is_touched && !std::exchange(one.is_touched, is_touched)) {
            ring(i, one.is_heart ? 1.0F : 0.85F);
        }
        one.is_touched = is_touched;
        if (heart.returns(pos)) {
            one.until_ring = 0.0F;
            one.rings_with = one.is_heart ? 1.0F : 0.6F;
        }
        if (one.until_ring) {
            *one.until_ring -= dt;
        }
        if (one.until_ring && *one.until_ring <= 0.0F) {
            one.until_ring.reset();
            one.excited = std::max(one.excited, one.rings_with);
            sound(one, one.rings_with);
            lake.push(pos, 0.45F, 5.0F * one.rings_with);
        }
        one.excited *= std::exp(-dt / CALMS);
        one.more = std::lerp(one.excited, one.more, std::exp(-dt / STARTS));
        one.age += dt;
        one.grows.move(one.is_grown ? growth(one.age / GROWS) : 1.0F);
        // They breathe, each in its own time.
        const f32 breath = 1.0F + (0.07F * std::sin(as<f32>(std::fmod(seconds_ * 0.9, 2.0 * std::numbers::pi)) + (one.pos.x * 1.7F) + (one.pos.y * 0.9F)));
        const f32 there = heart.light(pos);
        one.light.move(there * ((breath * std::clamp(one.age / GROWS, 0.0F, 1.0F)) + (1.3F * one.more)));
    }
    stepShards(dt);
}

void Crystals::stepShards(f32 dt) {
    for (Shard& one : shards_) {
        one.left -= dt;
        one.speed.z -= GRAVITY * dt;
        cook::Transform next = one.place.now;
        next.position += one.speed * dt;
        if (next.position.z < one.floor && one.speed.z < 0.0F) {
            next.position.z = one.floor;
            one.speed *= vec3f{0.5F, 0.5F, -0.3F};
            one.spin *= 0.5F;
        }
        next.rotation = glm::angleAxis(one.spin * dt, one.axis) * next.rotation;
        next.scale *= one.left < 0.4F ? std::exp(-dt / 0.12F) : 1.0F;
        one.place.move(next);
    }
    std::erase_if(shards_, [](const Shard& one) { return one.left <= 0.0F; });
}

void Crystals::show(SceneView& view, Params::Cave& params) const {
    const f32 power = params.power.get();
    const auto add = [&view](const ModelHnd& model, const Moving<cook::Transform>& place, const Color& color, f32 light) {
        view.models.push_back({.model = model, .place = place, .occluder = OCCLUDER_NONE, .is_lamp = true});
        view.models.back().colors[0] = Color::mix(Color::BLACK, color.toLinear(), std::min(light * 0.25F, 1.0F)).toSRGB();
    };
    for (const One& one : all_) {
        const Kind& kind = kinds_.at(one.kind);
        const Color color = colorOf(one, params);
        const auto place_of = [&](f32 grows) {
            return cook::Transform{
                .position = one.pos, .rotation = glm::angleAxis(one.turn, vec3f{0.0F, 0.0F, 1.0F}), .scale = vec3f{std::max(one.size * size_ * grows, 0.01F)}};
        };
        Moving<cook::Transform> place{place_of(one.grows.before)};
        place.now = place_of(one.grows.now);
        add(kind.model, place, color, one.light.now * power);

        const auto light_of = [&](f32 grows, f32 light) {
            const f32 size = one.size * size_ * grows;
            return GlowingLight{.center = one.pos + vec3f{0.0F, 0.0F, 0.42F * kind.height * size},
                                .half_width = std::max(0.55F * kind.radius * size, 0.02F),
                                .half_height = std::max(0.36F * kind.height * size, 0.02F),
                                .intensity = vec3f{color.toLinear()} * (POWER * power * light * size * size * kind.radius * kind.height / 0.6F)};
        };
        Moving<GlowingLight> glow{light_of(one.grows.before, one.light.before)};
        glow.now = light_of(one.grows.now, one.light.now);
        view.glows.push_back(glow);
    }
    for (const Shard& one : shards_) {
        add(shard_, one.place, params.color.get() == CrystalColor::MIXED ? one.color : COLORS.at(std::to_underlying(params.color.get()) - 1U),
            power * std::min(one.left, 1.0F));
    }
}

void Crystals::addObstacles(std::vector<CircleBody>& bodies, f32 size) const {
    for (const One& one : all_) {
        bodies.push_back(
            {.id = bodies.size() + 1, .pos = vec2f{one.pos}, .radius = std::max(radiusOf(one, size), 0.05F), .weight = std::numeric_limits<f32>::infinity()});
    }
}
}  // namespace showcase
