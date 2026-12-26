#include "Room.h"

#include <cmath>
#include <numbers>

namespace arena {
namespace {
constexpr vec3f FIRE{34.0F, 14.3F, 4.1F};  // What flame.gltf glows with

/// Around 1, and never the same for two fires
f32 flicker(f64 seconds, usize number) {
    const f64 t = seconds + (as<f64>(number) * 7.3);
    return as<f32>(1.0 + (0.05 * std::sin(t * 11.0)) + (0.04 * std::sin(t * 17.3)) + (0.03 * std::sin(t * 29.0)));
}
}  // namespace

void Room::Thing::read(lua::TableReader& r) {
    r.req("model", model);
    r.opt("at", at);
    r.opt("turns", turns);
    r.opt("radius", radius, {.min = 0});
    r.opt("fire", fire, {.min = 0});
    r.opt("small", small);
    r.opt("ground", ground);
    if (!at.empty() && (at.size() < 2 || at.size() > 3)) {
        r.fail("at", "expected { x, y } or { x, y, z }");
    }
    at.resize(3);
}

cook::Transform Room::Thing::place() const {
    return {.position = {at[0], at[1], at[2]}, .rotation = glm::angleAxis(turns * std::numbers::pi_v<f32> / 2.0F, vec3f{0, 0, 1})};
}

void Room::read(lua::TableReader& r) {
    r.req("size", size, {.min = 1});
    r.req("things", things);
}

std::vector<Wall> Room::walls(u32 layers) const {
    const vec2f end = size * 0.5F;
    const std::array corners{-end, vec2f{end.x, -end.y}, end, vec2f{-end.x, end.y}};
    std::vector<Wall> ret;
    ret.reserve(corners.size());
    for (usize i = 0; i < corners.size(); ++i) {
        ret.push_back({.from = corners.at(i), .to = corners.at((i + 1) % corners.size()), .layers = layers});
    }
    return ret;
}

void Room::show(SceneView& view, const ModelHnd& flame, f64 seconds) const {
    for (const auto& thing : things) {
        const auto place = thing.place();
        view.models.push_back(
            {.model = thing.model, .place = place, .occluder = thing.small || thing.fire > 0.0F ? OCCLUDER_NONE : OCCLUDER_SOLID, .is_ground = thing.ground});
        const auto* socket = thing.fire > 0.0F ? thing.model->socket("flame") : nullptr;
        if (socket == nullptr) {
            continue;
        }
        const f32 width = thing.fire * flicker(seconds, view.lights.size());
        const f32 height = thing.fire * 1.6F * flicker(seconds * 1.3, view.lights.size() + 50);
        // The flame stands in the coals.
        const vec3f middle = place.position + (place.rotation * socket->transform.position) + vec3f{0.0F, 0.0F, height * 0.6F};
        view.models.push_back({.model = flame, .place = cook::Transform{.position = middle, .scale = {width, width, height}}, .occluder = OCCLUDER_NORMAL});
        view.lights.push_back({.center = middle, .half_width = width, .half_height = height, .intensity = FIRE * (3.4F * width * width)});
    }
}
}  // namespace arena
