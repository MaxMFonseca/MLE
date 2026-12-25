#include "WorldReference.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <span>
#include <tuple>
#include <vector>

#include "mle/utils/Utils.h"

namespace mle::light {
namespace {
constexpr f32 TWO_PI = glm::two_pi<f32>();

struct Ray {
    vec3f dir;
    f32 solid_angle;  // That it stands for
};

/// Directions around an axis, spread evenly like the seeds of a sunflower.
class Cap {
  public:
    /// height is 1 - cos of the opening angle, so 1 is a hemisphere.
    Cap(vec3f axis, f32 height, u32 count, u32 spin) :
        axis_(axis),
        height_(height),
        count_(count),
        spin_(spin) {
        std::tie(x_, y_) = axesAround(axis);
    }

    [[nodiscard]] Ray operator[](u32 i) const {
        constexpr u32 GOLDEN = 2654435769U;  // 2^32 / golden ratio
        const f32 down = height_ * (as<f32>(i) + 0.5F) / as<f32>(count_);
        const f32 angle = as<f32>((i * GOLDEN) + spin_) * (TWO_PI * 0x1p-32F);
        const f32 side = std::sqrt(down * (2.0F - down));
        return {.dir = (axis_ * (1.0F - down)) + (((x_ * std::cos(angle)) + (y_ * std::sin(angle))) * side), .solid_angle = TWO_PI * height_ / as<f32>(count_)};
    }

  private:
    vec3f axis_;
    vec3f x_{0.0F};
    vec3f y_{0.0F};
    f32 height_;
    u32 count_;
    u32 spin_;
};

/// Rays that all hit an ellipsoid. In a space where it is a ball they are a cap.
class LightRays {
  public:
    LightRays(vec3f origin, vec3f center, vec3f half, vec2f facing, u32 count, u32 spin) :
        half_(half),
        facing_(facing),
        to_(turnBack(center - origin, facing) / half),
        cap_(glm::normalize(to_), capHeight(glm::length(to_)), count, spin) {}

    /// From inside, light comes from everywhere, and these rays make no sense.
    [[nodiscard]] bool outside() const { return glm::length(to_) > 1.05F; }

    [[nodiscard]] Ray operator[](u32 i) const {
        Ray ray = cap_[i];
        const vec3f stretched = turn(ray.dir * half_, facing_);
        const f32 length = glm::length(stretched);
        ray.dir = stretched / length;
        ray.solid_angle *= half_.x * half_.y * half_.z / (length * length * length);
        return ray;
    }

  private:
    static f32 capHeight(f32 distance) {
        const f32 sin2 = 1.0F / std::max(1.0F, distance * distance);
        return sin2 / (1.0F + std::sqrt(1.0F - sin2));
    }

    vec3f half_;
    vec2f facing_;
    vec3f to_;
    Cap cap_;
};

/// Another pattern of rays for each place, so what is left of an error does not look like a shape. Always the same for the same place.
u32 spinOf(vec3f pos) {
    const auto bits = std::bit_cast<vec3u>(pos);
    u32 hash = (bits.x * 73856093U) ^ (bits.y * 19349663U) ^ (bits.z * 83492791U);
    hash = (hash ^ (hash >> 16U)) * 0x45d9f3bU;
    return hash ^ (hash >> 16U);
}

f32 lengthInside(const NearFar& part, f32 end) {
    return std::max(0.0F, std::min(part.far, end) - part.near);
}

/// The light from one direction. Of everything that glows, only these glows and objects count.
vec3f radianceFrom(const Scene& scene, vec3f origin, vec3f dir, std::span<const Glow* const> glows, std::span<const Object* const> objects) {
    const Hit hit = scene.cast(origin, dir);
    vec3f ret = scene.sky;
    if (hit.any()) {
        const vec3f pos = origin + (dir * hit.t);
        Material material = scene.material(hit, pos);
        if (hit.object != nullptr && !std::ranges::contains(objects, hit.object)) {
            material.emission = vec3f{0.0F};
        }
        ret = scene.source(pos, scene.normal(hit, pos), material);
    }
    for (const Glow* glow : glows) {
        if (const auto part = glow->intersect(origin, dir)) {
            ret += glow->density() * lengthInside(*part, hit.t);
        }
    }
    return ret;
}
}  // namespace

std::pair<vec3f, vec3f> axesAround(vec3f n) {
    // Duff et al., Building an Orthonormal Basis, Revisited
    const f32 s = std::copysign(1.0F, n.z);
    const f32 a = -1.0F / (s + n.z);
    const f32 b = n.x * n.y * a;
    return {{1.0F + (s * n.x * n.x * a), s * b, -s * n.x}, {b, s + (n.y * n.y * a), -n.y}};
}

std::array<vec3f, NORMALS> testNormals(vec3f normal) {
    const f32 cos = std::cos(glm::radians(30.0F));
    const f32 sin = std::sin(glm::radians(30.0F));
    const auto [x, y] = axesAround(normal);
    const vec3f up = normal * cos;
    return {normal, up + (x * sin), up - (x * sin), up + (y * sin), up - (y * sin)};
}

WorldAnswer worldIrradiance(const Scene& scene, const Place& place, const WorldRays& rays) {
    const auto normals = testNormals(place.normal);
    const vec3f origin = place.pos + (place.normal * Scene::GAP);
    u32 spin = spinOf(place.pos);
    WorldAnswer ret;
    const auto add = [&](const Ray& ray, vec3f radiance) {
        for (usize n = 0; n < NORMALS; ++n) {
            ret.light[n] += radiance * (std::max(0.0F, glm::dot(normals[n], ray.dir)) * ray.solid_angle);
        }
    };

    // Small lights with their own rays. Those that are all around this place are left for the rays over the hemisphere.
    std::vector<const Glow*> wide_glows;
    for (const auto& glow : scene.glows) {
        const LightRays to_glow{origin, glow.center, glow.half, {1.0F, 0.0F}, rays.light, spin++};
        if (!to_glow.outside()) {
            wide_glows.push_back(&glow);
            continue;
        }
        const vec3f density = glow.density();
        for (u32 i = 0; i < rays.light; ++i) {
            const Ray ray = to_glow[i];
            const f32 cos = glm::dot(place.normal, ray.dir);
            const auto part = cos > 0.0F ? glow.intersect(origin, ray.dir) : std::nullopt;
            if (part) {
                const f32 seen = lengthInside(*part, scene.cast(origin, ray.dir, part->far).t);
                add(ray, density * seen);
                ret.kept_out += density * ((part->far - part->near - seen) * cos * ray.solid_angle);
            }
        }
    }
    std::vector<const Object*> wide_objects;
    for (const auto& object : scene.objects()) {
        const vec3f emission = object.material.emission * object.material.gi_scale;
        if (emission == vec3f{0.0F}) {
            continue;
        }
        // Rays to other shapes go into a ball around them, and many miss.
        const bool round = object.shape == Shape::ELLIPSOID;
        const u32 count = round ? rays.light : rays.sky;
        const LightRays to_object{origin, object.center, round ? object.half : vec3f{object.boundingRadius()}, object.facing, count, spin++};
        if (!to_object.outside()) {
            wide_objects.push_back(&object);
            continue;
        }
        for (u32 i = 0; i < count; ++i) {
            const Ray ray = to_object[i];
            const f32 cos = glm::dot(place.normal, ray.dir);
            if (cos <= 0.0F || !object.intersect(origin, ray.dir)) {
                continue;
            }
            if (scene.cast(origin, ray.dir).object == &object) {
                add(ray, emission);
            } else {
                ret.kept_out += emission * (cos * ray.solid_angle);
            }
        }
    }

    const Cap hemisphere{place.normal, 1.0F, rays.sky, spin};
    for (u32 i = 0; i < rays.sky; ++i) {
        const Ray ray = hemisphere[i];
        add(ray, radianceFrom(scene, origin, ray.dir, wide_glows, wide_objects));
    }
    return ret;
}
}  // namespace mle::light
