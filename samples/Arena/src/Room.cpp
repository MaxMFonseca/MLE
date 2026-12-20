#include "Room.h"

#include <cmath>
#include <numbers>

namespace arena {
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
}  // namespace arena
