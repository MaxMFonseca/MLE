#include "Scenes.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "mle/core/Assert.h"
#include "mle/utils/RNG.h"
#include "mle/utils/Utils.h"

namespace mle::light {
namespace {
constexpr f32 PI = glm::pi<f32>();

const Material STONE{.albedo = {0.45F, 0.43F, 0.4F}};
const Material BLACK{.albedo = vec3f{0.0F}};
const Material WOOD{.albedo = {0.3F, 0.19F, 0.1F}};
const Material LEAVES{.albedo = {0.12F, 0.3F, 0.08F}, .occluder = Occluder::THIN};
const Material ENEMY{.albedo = {0.35F, 0.25F, 0.3F}};
const Material GRASS{.albedo = {0.2F, 0.35F, 0.1F}, .occluder = Occluder::NONE};

vec2f direction(f32 angle) {
    return {std::cos(angle), std::sin(angle)};
}

/// From 0 to 1 between a and b, without a corner at the ends.
f32 ramp(f32 a, f32 b, f32 x) {
    const f32 t = std::clamp((x - a) / (b - a), 0.0F, 1.0F);
    return t * t * (3.0F - (2.0F * t));
}

/// Adds things that stand on the ground. They reach a bit into it, so no light gets through below them.
struct Builder {
    static constexpr f32 ROOT = 0.6F;

    Scene& scene;

    void stand(Shape shape, vec2f at, vec3f size, const Material& material, f32 angle = 0.0F) const {
        const vec3f half{size.x * 0.5F, size.y * 0.5F, (size.z + ROOT) * 0.5F};
        const f32 z = scene.ground.height(at) + size.z - half.z;
        scene.add({.shape = shape, .center = {at, z}, .half = half, .facing = direction(angle), .material = material});
    }
    void box(vec2f at, vec3f size, const Material& material = STONE, f32 angle = 0.0F) const { stand(Shape::BOX, at, size, material, angle); }
    void pillar(vec2f at, f32 radius, f32 height, const Material& material = STONE) const {
        stand(Shape::CYLINDER, at, {2.0F * radius, 2.0F * radius, height}, material);
    }
    void wall(vec2f from, vec2f to, f32 thick, f32 height, const Material& material = STONE) const {
        const vec2f along = to - from;
        box((from + to) * 0.5F, {glm::length(along), thick, height}, material, std::atan2(along.y, along.x));
    }
    void tree(vec2f at, f32 height, f32 crown, f32 crown_half_height = 0.2F) const {
        pillar(at, 0.22F, height, WOOD);
        const vec3f center{at, scene.ground.height(at) + height};
        scene.add({.shape = Shape::ELLIPSOID, .center = center, .half = {crown, crown, crown_half_height}, .material = LEAVES});
    }
    void bush(vec2f at, f32 radius) const {
        const vec3f half{radius, radius, radius * 0.7F};
        scene.add({.shape = Shape::ELLIPSOID, .center = {at, scene.ground.height(at) + (0.5F * half.z)}, .half = half, .material = GRASS});
    }
    void enemy(vec2f at) const {
        pillar(at, 0.35F, 1.4F, ENEMY);
        const vec3f head{at, scene.ground.height(at) + 1.55F};
        scene.add({.shape = Shape::ELLIPSOID, .center = head, .half = vec3f{0.25F}, .material = ENEMY});
    }
    /// The height is above the ground.
    void glow(vec2f at, f32 height, vec3f intensity, vec3f half) const {
        scene.glows.push_back({.center = {at, scene.ground.height(at) + height}, .half = half, .intensity = intensity});
    }
    void glow(vec2f at, f32 height, vec3f intensity, f32 radius = 0.2F) const { glow(at, height, intensity, vec3f{radius}); }
    /// Something flat on the ground that glows. It could not light flat ground, so its light starts higher up.
    void mark(vec2f at, vec3f intensity, f32 radius) const {
        constexpr f32 GI_HEIGHT = 0.75F;
        glow(at, GI_HEIGHT, intensity, {radius, radius, 0.05F});
    }
};

/// Places that are not too close to each other.
std::vector<vec2f> scatter(RNG& rng, usize count, vec2f min, vec2f max, f32 distance) {
    std::vector<vec2f> ret;
    for (u32 tries = 0; ret.size() < count && tries < 10'000; ++tries) {
        const vec2f p{rng.rngf(min.x, max.x), rng.rngf(min.y, max.y)};
        if (std::ranges::all_of(ret, [&](vec2f q) { return glm::distance(p, q) >= distance; })) {
            ret.push_back(p);
        }
    }
    MLE_CHECK(ret.size() == count, "no room for {} places", count);
    return ret;
}

// The order in which arguments are calculated is up to the compiler. So each random number goes into a variable of its own, or a seed would
// mean another scene on another system.

/// The weapon glow of an enemy, on its way around it.
void addWeapon(const Builder& b, RNG& rng, vec2f at, f32 time) {
    const vec3f color = rng.maybe() ? vec3f{1.0F, 0.45F, 0.15F} : vec3f{0.3F, 0.6F, 1.0F};
    const f32 start = rng.rngf(0.0F, 2.0F * PI);
    const f32 speed = rng.rngf(2.0F, 5.0F);
    const f32 power = rng.rngf(0.5F, 1.2F);
    const f32 radius = rng.rngf(0.1F, 0.18F);
    const f32 angle = start + (speed * time);
    b.glow(at + (0.65F * direction(angle)), 1.0F + (0.25F * std::sin(angle)), color * power, radius);
}

Scene furnace(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{1.0F};
    return s;
}

Scene glowSphere(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{0.02F};
    s.add({.shape = Shape::ELLIPSOID,
           .center = {0.0F, 0.5F, 2.0F},
           .half = vec3f{0.5F},
           .material = {.albedo = vec3f{0.0F}, .emission = {9.0F, 6.0F, 3.0F}, .occluder = Occluder::NORMAL}});
    return s;
}

Scene longWall(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{1.0F};
    Builder{s}.box({0.0F, 2.5F}, {400.0F, 1.0F, 3.0F}, BLACK);
    return s;
}

Scene noWall(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{0.01F};
    Builder{s}.glow({-3.0F, 0.0F}, 1.5F, {6.0F, 5.0F, 4.0F}, 0.25F);
    return s;
}

Scene blackWall(f32 time) {
    Scene s = noWall(time);
    Builder{s}.wall({0.0F, -5.0F}, {0.0F, 5.0F}, 0.4F, 3.0F, BLACK);
    return s;
}

Scene room(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{0.02F};
    const Builder b{s};
    constexpr f32 THICK = 0.3F;
    constexpr f32 HEIGHT = 3.0F;
    b.wall({-4.0F, 3.0F}, {4.0F, 3.0F}, THICK, HEIGHT);
    b.wall({-4.0F, -3.0F}, {-4.0F, 3.0F}, THICK, HEIGHT);
    b.wall({4.0F, -3.0F}, {4.0F, 3.0F}, THICK, HEIGHT);
    b.wall({-4.0F, -3.0F}, {-1.0F, -3.0F}, THICK, HEIGHT);
    b.wall({0.6F, -3.0F}, {4.0F, -3.0F}, THICK, HEIGHT);
    b.box({2.5F, 1.8F}, {1.0F, 1.0F, 1.0F}, WOOD, 0.4F);
    b.pillar({-2.0F, 0.5F}, 0.3F, 2.0F);
    b.glow({0.4F, -5.5F}, 1.5F, {12.0F, 8.0F, 4.0F}, 0.25F);
    return s;
}

Scene crownLamp(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{0.04F, 0.05F, 0.08F};
    const Builder b{s};
    b.tree({0.0F, 0.5F}, 3.6F, 2.4F);
    b.tree({-6.5F, 2.0F}, 4.2F, 2.0F, 0.35F);
    b.tree({6.0F, -1.5F}, 3.0F, 1.7F, 0.15F);
    b.glow({0.9F, 0.0F}, 1.5F, {7.0F, 4.5F, 2.0F});
    b.box({-3.0F, -2.5F}, {1.2F, 1.2F, 1.2F}, STONE, 0.5F);
    return s;
}

Scene enemies(f32 time) {
    Scene s;
    s.sky = vec3f{0.03F, 0.03F, 0.05F};
    const Builder b{s};
    RNG rng{40};
    for (const vec2f at : scatter(rng, 40, {-14.0F, -7.0F}, {14.0F, 9.0F}, 1.6F)) {
        b.enemy(at);
        addWeapon(b, rng, at, time);
    }
    return s;
}

Scene projectiles(f32 time) {
    Scene s;
    s.sky = vec3f{0.03F, 0.03F, 0.05F};
    const Builder b{s};
    RNG rng{14};
    for (const vec2f at : scatter(rng, 5, {-12.0F, -5.0F}, {12.0F, 7.0F}, 5.0F)) {
        const vec3f size{rng.rngf(1.0F, 2.5F), rng.rngf(1.0F, 2.5F), rng.rngf(1.0F, 2.5F)};
        b.box(at, size, STONE, rng.rngf(0.0F, PI));
    }
    for (const vec2f at : scatter(rng, 14, {-14.0F, -7.0F}, {14.0F, 9.0F}, 2.0F)) {
        const vec2f speed = direction(rng.rngf(0.0F, 2.0F * PI)) * 8.0F;
        const f32 power = rng.rngf(1.0F, 2.5F);
        b.glow(at + (speed * time), 1.0F, vec3f{0.35F, 0.7F, 1.0F} * power, rng.rngf(0.12F, 0.25F));
    }
    for (const vec2f at : scatter(rng, 6, {-12.0F, -6.0F}, {12.0F, 8.0F}, 4.0F)) {
        const f32 power = rng.rngf(1.5F, 4.0F);
        b.mark(at, vec3f{1.0F, 0.25F, 0.1F} * power, rng.rngf(0.7F, 1.6F));
    }
    return s;
}

/// Lava in a channel. How far its middle is away from the x axis: river(x)
f32 river(f32 x) {
    return (2.5F * std::sin(x * 0.25F)) - 1.0F;
}

void addRiver(Scene& s, f32 half_width, vec3f emission) {
    s.paint = [half_width, emission](vec2f p, Material& m) {
        if (std::abs(p.y - river(p.x)) < half_width && std::abs(p.x) < 48.0F) {
            m = {.albedo = vec3f{0.02F}, .emission = emission};
        }
    };
}

Scene lavaRiver(f32 /*time*/) {
    constexpr f32 HALF_WIDTH = 1.3F;
    Scene s;
    s.sky = vec3f{0.03F};
    s.ground = Ground{[](vec2f p) { return -0.6F * (1.0F - ramp(HALF_WIDTH, HALF_WIDTH + 0.8F, std::abs(p.y - river(p.x)))); }};
    addRiver(s, HALF_WIDTH, {4.0F, 1.1F, 0.15F});
    const Builder b{s};
    b.box({-6.0F, 1.2F}, {1.5F, 1.0F, 2.0F}, STONE, 0.3F);
    b.box({3.0F, 4.6F}, {4.0F, 0.6F, 3.0F}, STONE, 0.1F);
    b.box({6.0F, -2.5F}, {1.5F, 1.5F, 1.0F}, STONE, 0.8F);
    b.pillar({0.0F, -4.0F}, 0.5F, 3.0F);
    b.tree({-10.0F, -4.8F}, 3.5F, 2.0F);
    b.enemy({-2.0F, 1.0F});
    b.enemy({9.0F, 3.8F});
    b.enemy({-8.5F, 0.4F});
    return s;
}

void addSun(Scene& s, vec3f dir, vec3f color) {
    s.sun_dir = glm::normalize(dir);
    s.sun = color;
}

Scene sunlitWall(f32 /*time*/) {
    Scene s;
    s.soil.albedo = vec3f{0.7F};
    s.sky = {0.15F, 0.2F, 0.3F};
    addSun(s, {-0.4F, -0.8F, 0.7F}, {3.0F, 2.8F, 2.5F});
    const Builder b{s};
    b.wall({-4.0F, 2.0F}, {4.0F, 2.0F}, 0.5F, 3.0F, {.albedo = {0.8F, 0.06F, 0.04F}});
    b.wall({-9.0F, -1.0F}, {-7.0F, 3.0F}, 0.5F, 2.0F, {.albedo = {0.05F, 0.7F, 0.08F}});
    b.box({8.0F, -1.0F}, {2.0F, 2.0F, 2.0F}, {.albedo = {0.1F, 0.2F, 0.8F}}, 0.6F);
    return s;
}

Scene steepSlope(f32 /*time*/) {
    Scene s;
    s.sky = {0.08F, 0.1F, 0.14F};
    s.soil.albedo = {0.4F, 0.36F, 0.28F};
    addSun(s, {-0.7F, -0.5F, 0.6F}, {1.6F, 1.4F, 1.1F});
    s.ground = Ground{[](vec2f p) {
        const f32 foot = -1.0F + (1.5F * std::sin(p.x * 0.3F));
        return 9.0F * ramp(foot, foot + 8.0F, p.y) * ramp(47.0F, 38.0F, std::max(std::abs(p.x), std::abs(p.y)));
    }};
    const Builder b{s};
    b.glow({1.0F, -2.5F}, 1.2F, {6.0F, 3.5F, 1.5F});
    b.glow({-7.0F, 4.0F}, 1.2F, {1.5F, 3.0F, 6.0F});
    b.box({5.0F, -3.5F}, {1.5F, 1.5F, 2.0F}, STONE, 0.4F);
    b.tree({-3.0F, -4.0F}, 3.0F, 1.6F);
    b.pillar({4.0F, 8.5F}, 0.5F, 2.5F);
    return s;
}

Scene edgeLamp(f32 /*time*/) {
    Scene s;
    s.sky = vec3f{0.02F};
    const Builder b{s};
    b.glow({14.6F, 0.0F}, 1.2F, {6.0F, 5.0F, 4.0F});
    b.box({12.0F, 2.5F}, {1.5F, 1.5F, 1.5F}, STONE, 0.3F);
    b.pillar({11.0F, -2.5F}, 0.4F, 2.5F);
    b.wall({7.0F, -3.0F}, {7.0F, 3.0F}, 0.4F, 2.0F);
    return s;
}

/// A bit of everything.
Scene yard(f32 /*time*/) {
    Scene s;
    s.sky = {0.08F, 0.1F, 0.15F};
    addSun(s, {0.6F, -0.5F, 0.5F}, {0.8F, 0.6F, 0.4F});
    const Builder b{s};
    b.glow({0.5F, -0.5F}, 1.2F, {5.0F, 3.0F, 1.2F});
    b.box({3.5F, 1.5F}, {1.5F, 1.0F, 1.5F}, STONE, 0.4F);
    b.box({-3.0F, 2.5F}, {3.0F, 0.5F, 2.5F}, {.albedo = {0.7F, 0.15F, 0.1F}}, -0.2F);
    b.box({-4.5F, -2.0F}, {1.0F, 1.0F, 0.8F}, WOOD, 0.9F);
    b.pillar({1.5F, -3.0F}, 0.3F, 2.0F);
    b.pillar({6.5F, -1.0F}, 0.5F, 3.0F);
    b.tree({-7.5F, 0.5F}, 3.5F, 1.8F);
    b.enemy({2.0F, 4.0F});
    b.enemy({-1.0F, 1.2F});
    b.bush({-1.8F, -1.5F}, 0.5F);
    s.lamps.push_back({.pos = {8.0F, 3.0F, 2.5F}, .intensity = {2.0F, 3.0F, 6.0F}, .reach = 9.0F});
    return s;
}

/// Hills, a slope, a river on flat ground, or nothing of that.
void addRandomGround(Scene& s, RNG& rng) {
    // Flat again where the grid ends.
    const auto border = [](vec2f p) { return ramp(47.0F, 35.0F, std::max(std::abs(p.x), std::abs(p.y))); };
    const f32 kind = rng.rngf();
    if (kind < 0.3F) {
        const vec3f phase{rng.rngf(0.0F, 6.0F), rng.rngf(0.0F, 6.0F), rng.rngf(0.0F, 6.0F)};
        const f32 size = rng.rngf(0.3F, 1.5F);
        s.ground = Ground{[=](vec2f p) {
            const f32 hills = std::sin((p.x * 0.31F) + phase.x) + std::sin((p.y * 0.37F) + phase.y) + (0.5F * std::sin(((p.x + p.y) * 0.6F) + phase.z));
            return size * hills * border(p);
        }};
    } else if (kind < 0.5F) {
        const vec2f up = direction(rng.rngf(0.0F, 2.0F * PI));
        const f32 height = rng.rngf(2.0F, 8.0F);
        const f32 foot = rng.rngf(-4.0F, 6.0F);
        s.ground = Ground{[=](vec2f p) { return height * ramp(foot, foot + (height * 1.2F), glm::dot(p, up)) * border(p); }};
    } else if (kind < 0.65F) {
        const f32 half_width = rng.rngf(0.8F, 1.6F);
        addRiver(s, half_width, vec3f{1.0F, 0.3F, 0.05F} * rng.rngf(1.5F, 5.0F));
    }
}

/// Everything at once, but nothing that no game would have.
Scene randomScene(u64 seed, f32 time) {
    RNG rng{seed};
    const auto color = [&](f32 min, f32 max) { return vec3f{rng.rngf(min, max), rng.rngf(min, max), rng.rngf(min, max)}; };
    const auto stone = [&] { return Material{.albedo = color(0.05F, 0.8F)}; };
    /// Fire, magic or something between, with a random strength.
    const auto fire = [&](f32 min, f32 max) {
        const vec3f magic = color(0.1F, 1.0F);
        const vec3f hue = glm::mix(vec3f{1.0F, 0.5F, 0.15F}, magic, rng.rngf());
        return hue * rng.rngf(min, max);
    };

    Scene s;
    s.soil = stone();
    // From a dark cave to a bright day.
    const bool day = rng.maybe();
    s.sky = color(0.7F, 1.0F);
    s.sky *= day ? rng.rngf(0.15F, 0.8F) : rng.rngf(0.01F, 0.06F);
    if (day || rng.maybe(0.3F)) {
        const vec2f side = direction(rng.rngf(0.0F, 2.0F * PI));
        const f32 low = rng.rngf(0.3F, 1.2F);
        const vec3f sun = color(0.7F, 1.0F);
        addSun(s, {side * low, 0.8F}, sun * (day ? rng.rngf(1.0F, 3.5F) : 0.2F));
    }
    addRandomGround(s, rng);

    const Builder b{s};
    auto places = scatter(rng, 60, {-15.0F, -8.0F}, {15.0F, 10.0F}, 1.9F);
    const auto place = [&] {
        const vec2f p = places.back();
        places.pop_back();
        return p;
    };
    for (u64 n = rng.rngu(0, 8); n > 0; --n) {
        const vec3f size{rng.rngf(0.5F, 3.0F), rng.rngf(0.5F, 3.0F), rng.rngf(0.4F, 3.0F)};
        const auto material = stone();
        b.box(place(), size, material, rng.rngf(0.0F, PI));
    }
    for (u64 n = rng.rngu(0, 5); n > 0; --n) {
        const vec2f from = place();
        const vec2f along = direction(rng.rngf(0.0F, 2.0F * PI));
        const f32 length = rng.rngf(2.0F, 8.0F);
        const f32 thick = rng.rngf(0.15F, 0.6F);
        const f32 height = rng.rngf(1.0F, 3.5F);
        b.wall(from, from + (along * length), thick, height, stone());
    }
    for (u64 n = rng.rngu(0, 6); n > 0; --n) {
        const f32 radius = rng.rngf(0.15F, 0.7F);
        const f32 height = rng.rngf(1.0F, 4.0F);
        b.pillar(place(), radius, height, stone());
    }
    for (u64 n = rng.rngu(0, 6); n > 0; --n) {
        const f32 height = rng.rngf(2.5F, 5.0F);
        const f32 crown = rng.rngf(1.0F, 2.6F);
        b.tree(place(), height, crown, rng.rngf(0.1F, 0.5F));
    }
    for (u64 n = rng.rngu(0, 6); n > 0; --n) {
        const vec2f at = place();
        b.bush(at, rng.rngf(0.3F, 0.7F));
    }
    for (u64 n = rng.rngu(0, 14); n > 0; --n) {
        const vec2f at = place();
        b.enemy(at);
        if (rng.maybe()) {
            addWeapon(b, rng, at, time);
        }
    }
    for (u64 n = rng.rngu(0, 5); n > 0; --n) {
        const f32 height = rng.rngf(0.6F, 2.5F);
        const vec3f intensity = fire(1.0F, 8.0F);
        b.glow(place(), height, intensity, rng.rngf(0.1F, 0.4F));
    }
    for (u64 n = rng.rngu(0, 4); n > 0; --n) {
        const vec3f intensity = fire(1.0F, 4.0F);
        b.mark(place(), intensity, rng.rngf(0.5F, 1.8F));
    }
    for (u64 n = rng.rngu(0, 2); n > 0; --n) {
        const vec2f at = place();
        const f32 radius = rng.rngf(0.2F, 0.6F);
        const f32 z = s.ground.height(at) + radius + rng.rngf(0.2F, 2.0F);
        const vec3f emission = fire(2.0F, 8.0F);
        const f32 gi_scale = rng.maybe(0.8F) ? 1.0F : 0.0F;
        s.add({.shape = Shape::ELLIPSOID,
               .center = {at, z},
               .half = vec3f{radius},
               .material = {.emission = emission, .gi_scale = gi_scale, .occluder = Occluder::NORMAL}});
    }
    for (u64 n = rng.rngu(0, 2); n > 0; --n) {
        const vec2f at = place();
        const f32 z = s.ground.height(at) + rng.rngf(1.5F, 3.5F);
        const vec3f intensity = fire(2.0F, 8.0F);
        s.lamps.push_back({.pos = {at, z}, .intensity = intensity, .reach = rng.rngf(6.0F, 12.0F)});
    }
    return s;
}

struct NamedScene {
    std::string_view name;
    Scene (*make)(f32 time);
};
constexpr std::array SCENES{
    NamedScene{"furnace", furnace},         NamedScene{"glow_sphere", glowSphere},
    NamedScene{"long_wall", longWall},      NamedScene{"black_wall", blackWall},
    NamedScene{"no_wall", noWall},          NamedScene{"room", room},
    NamedScene{"crown_lamp", crownLamp},    NamedScene{"enemies", enemies},
    NamedScene{"projectiles", projectiles}, NamedScene{"lava_river", lavaRiver},
    NamedScene{"sunlit_wall", sunlitWall},  NamedScene{"steep_slope", steepSlope},
    NamedScene{"edge_lamp", edgeLamp},      NamedScene{"yard", yard},
};
constexpr auto NAMES = [] {
    std::array<std::string_view, SCENES.size()> ret;
    std::ranges::transform(SCENES, ret.begin(), &NamedScene::name);
    return ret;
}();
}  // namespace

std::span<const std::string_view> sceneNames() {
    return NAMES;
}

Expected<Scene> makeScene(std::string_view name, f32 time) {
    constexpr std::string_view SEED = "seed";
    Scene ret;
    if (const auto it = std::ranges::find(SCENES, name, &NamedScene::name); it != SCENES.end()) {
        ret = it->make(time);
    } else if (name.starts_with(SEED)) {
        u64 seed = 0;
        const char* end = name.data() + name.size();
        const auto [ptr, error] = std::from_chars(name.data() + SEED.size(), end, seed);
        if (error != std::errc{} || ptr != end) {
            return std::unexpected(Result::PARSE_ERROR);
        }
        ret = randomScene(seed, time);
    } else {
        return std::unexpected(Result::NOT_FOUND);
    }
    ret.name = name;
    return ret;
}
}  // namespace mle::light
