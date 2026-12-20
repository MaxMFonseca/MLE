#include "Place.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace showcase {
void Place::Thing::read(lua::TableReader& r) {
    r.req("model", model);
    r.opt("at", at);
    r.opt("turns", turns);
    r.opt("size", size, {.min = 0.01});
    r.opt("radius", radius, {.min = 0});
    r.opt("wall", wall, {.min = 0});
    r.opt("bodies", bodies);
    r.opt("plot", plot, {.min = 0});
    r.opt("floats", floats);
    r.opt("fire", fire, {.min = 0});
    r.opt("power", power, {.min = 0});
    r.opt("shadow", shadow);
    r.opt("hollow", hollow);
    r.opt("embers", embers);
    r.opt("small", small);
    r.opt("ground", ground);
    r.opt("only_shadow", only_shadow);
    r.opt("role", role);
    r.opt("tint", tint);
    r.opt("clip", clip);
    r.opt("toast", toast);
    r.opt("holds", holds);
    if (!at.empty() && (at.size() < 2 || at.size() > 3)) {
        r.fail("at", "expected { x, y } or { x, y, z }");
    }
    at.resize(3);
}

cook::Transform Place::Thing::place() const {
    return {.position = {at[0], at[1], at[2]}, .rotation = glm::angleAxis(turns * std::numbers::pi_v<f32> / 2.0F, vec3f{0, 0, 1}), .scale = vec3f{size}};
}

void Place::Podium::read(lua::TableReader& r) {
    r.req("center", center);
    r.req("size", size, {.min = 1});
    r.req("height", height, {.min = 0});
    r.opt("steps", steps, {.min = 0.1});
}

void Place::Hills::read(lua::TableReader& r) {
    r.opt("cell", cell, {.min = 0.1});
    r.req("heights", heights);
    r.opt("ways", ways);
    r.opt("way_width", way_width, {.min = 0.1});
    const auto side = as<usize>(std::lround(std::sqrt(as<f64>(heights.size()))));
    if (side < 2 || side * side != heights.size()) {
        r.fail("heights", "expected as many rows as columns");
    }
}

void Place::read(lua::TableReader& r) {
    r.req("start", start);
    r.opt("turns", turns);
    r.opt("heights", heights);
    r.opt("middle", middle);
    r.opt("reach", reach);
    r.req("opening", opening);
    r.req("menu", menu);
    r.req("tour", tour);
    r.opt("topics", topics);
    r.opt("podiums", podiums);
    r.req("things", things);
    r.opt("hills", hills);
    r.opt("spots", spots);
    r.opt("perches", perches);
    r.opt("carries", carries);
    r.opt("values", values);
}

f32 Place::heightAt(vec2f pos) const {
    f32 ret = 0.0F;
    for (const Podium& podium : podiums) {
        const vec2f from = podium.center - (podium.size / 2.0F);
        if (std::abs(pos.x - podium.center.x) <= podium.size.x / 2.0F && pos.y >= from.y && pos.y <= from.y + podium.size.y) {
            ret = std::max(ret, podium.height * std::min((pos.y - from.y) / podium.steps, 1.0F));
        }
    }
    return ret;
}

std::vector<Wall> Place::walls() const {
    std::vector<Wall> ret;
    for (const Thing& thing : things) {
        if (thing.wall > 0.0F) {
            const f32 angle = thing.turns * std::numbers::pi_v<f32> / 2.0F;
            const vec2f half = vec2f{std::cos(angle), std::sin(angle)} * (thing.wall / 2.0F);
            ret.push_back({.from = thing.pos() - half, .to = thing.pos() + half});
        }
    }
    for (const Podium& podium : podiums) {
        const vec2f half = podium.size / 2.0F;
        for (const f32 side : {-half.x, half.x}) {
            ret.push_back({.from = podium.center + vec2f{side, -half.y}, .to = podium.center + vec2f{side, half.y}});
        }
        ret.push_back({.from = podium.center + vec2f{-half.x, half.y}, .to = podium.center + half});
    }
    return ret;
}

std::vector<CircleBody> Place::obstacles() const {
    std::vector<CircleBody> ret;
    const auto add = [&ret](vec2f pos, f32 radius) {
        if (radius > 0.0F) {
            ret.push_back({.id = ret.size() + 1, .pos = pos, .radius = radius, .weight = std::numeric_limits<f32>::infinity()});
        }
    };
    for (const Thing& thing : things) {
        add(thing.pos(), thing.radius);
        for (const vec3f& body : thing.bodies) {
            add(vec2f{thing.place().matrix() * vec4f{vec2f{body}, 0.0F, 1.0F}}, body.z * thing.size);
        }
    }
    return ret;
}

PathGrid Place::paths(vec2f center, vec2f size) const {
    constexpr f32 CELL = 0.5F;
    const auto bodies = obstacles();
    const vec2i first{glm::floor((center - (size / 2.0F)) / CELL)};
    const vec2i count = vec2i{glm::ceil((center + (size / 2.0F)) / CELL)} - first;
    PathGrid ret{first, count, CELL};
    for (i32 y = first.y; y < first.y + count.y; ++y) {
        for (i32 x = first.x; x < first.x + count.x; ++x) {
            const vec2f middle = ret.middle({x, y});
            const auto touches = [&](const CircleBody& body) {
                const vec2f way = glm::max(glm::abs(body.pos - middle) - (CELL / 2.0F), 0.0F);
                return glm::length(way) < body.radius;
            };
            if (std::ranges::any_of(bodies, touches)) {
                ret.block({x, y});
            }
        }
    }
    return ret;
}
}  // namespace showcase
