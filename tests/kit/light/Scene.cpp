#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "mle/core/Assert.h"
#include "mle/utils/Utils.h"

namespace mle::light {
namespace {
constexpr f32 INV_PI = glm::one_over_pi<f32>();

/// Limits the part of a line that is inside of -1 to 1 along one axis.
bool clipSlab(f32 origin, f32 dir, NearFar& part) {
    if (dir == 0.0F) {
        return std::abs(origin) <= 1.0F;
    }
    const f32 a = (-1.0F - origin) / dir;
    const f32 b = (1.0F - origin) / dir;
    part.near = std::max(part.near, std::min(a, b));
    part.far = std::min(part.far, std::max(a, b));
    return part.near < part.far;
}

/// The same for a ball (N = 3) or an upright cylinder (N = 2) with radius 1.
template <int N>
bool clipRound(const glm::vec<N, f32>& origin, const glm::vec<N, f32>& dir, NearFar& part) {
    const f32 speed2 = glm::dot(dir, dir);
    if (speed2 == 0.0F) {
        return glm::dot(origin, origin) <= 1.0F;
    }
    // From the closest point to the center, because the usual formula is not exact enough for small things far away.
    const f32 closest = -glm::dot(origin, dir) / speed2;
    const auto offset = origin + (dir * closest);
    const f32 rest = 1.0F - glm::dot(offset, offset);
    if (rest <= 0.0F) {
        return false;
    }
    const f32 half = std::sqrt(rest / speed2);
    part.near = std::max(part.near, closest - half);
    part.far = std::min(part.far, closest + half);
    return part.near < part.far;
}

/// Whether a ray gets into a sphere, given as its center and squared radius.
bool mayHit(vec4f sphere, vec3f origin, vec3f dir) {
    const vec3f to = vec3f{sphere} - origin;
    const vec3f beside = glm::cross(to, dir);
    return glm::dot(beside, beside) <= sphere.w && (glm::dot(to, dir) >= 0.0F || glm::dot(to, to) <= sphere.w);
}
}  // namespace

f32 thickness(Occluder occluder) {
    switch (occluder) {
        case Occluder::THIN:
            return 0.3F;
        case Occluder::NORMAL:
            return 0.4F;
        case Occluder::SOLID:
            return inf<f32>();
        case Occluder::NONE:
            return 0.0F;
    }
    MLE_UNREACHABLE;
}

vec3f turn(vec3f v, vec2f facing) {
    return {(v.x * facing.x) - (v.y * facing.y), (v.x * facing.y) + (v.y * facing.x), v.z};
}

vec3f turnBack(vec3f v, vec2f facing) {
    return turn(v, {facing.x, -facing.y});
}

std::optional<NearFar> Object::intersect(vec3f origin, vec3f dir) const {
    const vec3f o = turnBack(origin - center, facing) / half;
    const vec3f d = turnBack(dir, facing) / half;
    NearFar part{.near = 0.0F, .far = inf<f32>()};
    bool hit = false;
    switch (shape) {
        case Shape::ELLIPSOID:
            hit = clipRound<3>(o, d, part);
            break;
        case Shape::BOX:
            hit = clipSlab(o.x, d.x, part) && clipSlab(o.y, d.y, part) && clipSlab(o.z, d.z, part);
            break;
        case Shape::CYLINDER:
            hit = clipRound<2>(vec2f{o}, vec2f{d}, part) && clipSlab(o.z, d.z, part);
            break;
    }
    return hit ? std::optional{part} : std::nullopt;
}

vec3f Object::normal(vec3f pos) const {
    const vec3f p = turnBack(pos - center, facing) / half;
    vec3f n{0.0F, 0.0F, std::copysign(1.0F, p.z)};
    const vec3f size = glm::abs(p);
    if (shape == Shape::ELLIPSOID) {
        n = glm::normalize(p / half);
    } else if (shape == Shape::CYLINDER && size.z < glm::length(vec2f{p})) {
        n = glm::normalize(vec3f{p.x / half.x, p.y / half.y, 0.0F});
    } else if (shape == Shape::BOX && size.z < std::max(size.x, size.y)) {
        n = size.x > size.y ? vec3f{std::copysign(1.0F, p.x), 0.0F, 0.0F} : vec3f{0.0F, std::copysign(1.0F, p.y), 0.0F};
    }
    return turn(n, facing);
}

f32 Object::boundingRadius() const {
    switch (shape) {
        case Shape::ELLIPSOID:
            return std::max({half.x, half.y, half.z});
        case Shape::BOX:
            return glm::length(half);
        case Shape::CYLINDER:
            return std::hypot(std::max(half.x, half.y), half.z);
    }
    MLE_UNREACHABLE;
}

vec3f Glow::density() const {
    return intensity / (4.0F / 3.0F * glm::pi<f32>() * half.x * half.y * half.z);
}

std::optional<NearFar> Glow::intersect(vec3f origin, vec3f dir) const {
    NearFar part{.near = 0.0F, .far = inf<f32>()};
    return clipRound<3>((origin - center) / half, dir / half, part) ? std::optional{part} : std::nullopt;
}

void Scene::add(const Object& object) {
    MLE_CHECK(std::abs(glm::length(object.facing) - 1.0F) < 1e-3F, "{} is not a direction", object.facing);
    objects_.push_back(object);
    // A little larger, so rounding never hides anything.
    const f32 radius = (object.boundingRadius() * 1.001F) + 1e-3F;
    bounds_.emplace_back(object.center, object.material.occluder == Occluder::NONE ? -1.0F : radius * radius);
}

void Scene::addHit(Hit& hit, const Object& object, vec3f origin, vec3f dir) const {
    if (const auto part = object.intersect(origin, dir); part && part->near < hit.t) {
        hit = {.t = part->near, .object = &object};
    }
}

Hit Scene::see(vec3f origin, vec3f dir) const {
    Hit hit = cast(origin, dir);
    for (const auto& object : objects_) {
        if (object.material.occluder == Occluder::NONE) {
            addHit(hit, object, origin, dir);
        }
    }
    return hit;
}

Hit Scene::cast(vec3f origin, vec3f dir, f32 t_max) const {
    Hit hit{.t = ground.intersect(origin, dir, t_max)};
    for (usize i = 0; i < bounds_.size(); ++i) {
        if (mayHit(bounds_[i], origin, dir)) {
            addHit(hit, objects_[i], origin, dir);
        }
    }
    return hit.t < t_max ? hit : Hit{};
}

bool Scene::blocked(vec3f origin, vec3f dir, f32 t_max) const {
    for (usize i = 0; i < bounds_.size(); ++i) {
        if (!mayHit(bounds_[i], origin, dir)) {
            continue;
        }
        const auto part = objects_[i].intersect(origin, dir);
        if (part && part->near < t_max) {
            return true;
        }
    }
    return ground.intersect(origin, dir, t_max) < inf<f32>();
}

Material Scene::material(const Hit& hit, vec3f pos) const {
    if (hit.object != nullptr) {
        return hit.object->material;
    }
    Material ret = soil;
    if (paint) {
        paint(vec2f{pos}, ret);
    }
    return ret;
}

vec3f Scene::normal(const Hit& hit, vec3f pos) const {
    return hit.object != nullptr ? hit.object->normal(pos) : ground.normal(vec2f{pos});
}

vec3f Scene::direct(vec3f pos, vec3f normal) const {
    const vec3f origin = pos + (normal * GAP);
    vec3f light{0.0F};
    const f32 sun_cos = glm::dot(normal, sun_dir);
    if (sun_cos > 0.0F && sun != vec3f{0.0F} && !blocked(origin, sun_dir)) {
        light += sun * sun_cos;
    }
    for (const auto& lamp : lamps) {
        const vec3f to = lamp.pos - origin;
        const f32 distance = glm::length(to);
        const f32 cos = glm::dot(normal, to) / distance;
        if (cos <= 0.0F || distance >= lamp.reach || blocked(origin, to / distance, distance)) {
            continue;
        }
        const f32 fade = 1.0F - std::pow(distance / lamp.reach, 4.0F);
        light += lamp.intensity * (cos * fade * fade / (distance * distance));
    }
    return light;
}

vec3f Scene::source(vec3f pos, vec3f normal, const Material& material) const {
    vec3f ret = material.emission * material.gi_scale;
    if (material.albedo != vec3f{0.0F}) {
        ret += material.albedo * INV_PI * direct(pos, normal);
    }
    return ret;
}

vec3f Scene::farGround() const {
    return (soil.emission * soil.gi_scale) + (soil.albedo * INV_PI * sun * std::max(0.0F, sun_dir.z));
}
}  // namespace mle::light
