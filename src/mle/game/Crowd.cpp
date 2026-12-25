#include "Crowd.h"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <utility>
#include <vector>

#include "SpatialGrid.h"
#include "mle/core/Logger.h"
#include "mle/utils/RNG.h"
#include "mle/utils/Utils.h"

namespace mle {
namespace {
constexpr int ROUNDS = 6;            // Of pushing. With more a heap comes apart in fewer steps.
constexpr f64 MOST_PUSHES = 6.0;     // So many circles touch one of the same size.
constexpr f64 MAX_OVERLAP = 0.01;    // Of the sum of the radii. Two bodies with less leave each other alone, or a heap would never come to rest.
constexpr f64 GOOD_OVERLAP = 0.008;  // Pushes end here.
constexpr f64 MAX_PARTS = 32.0;      // Of a long way
constexpr f32 LARGEST = 1e7F;        // Of all numbers. A float has no digits left for a crowd then.

struct Line {
    vec2d from;
    vec2d dir;
    f64 length;

    explicit Line(const Wall& wall) :
        from(wall.from),
        dir(vec2d{wall.to} - from),
        length(glm::length(dir)) {
        dir = length > 0.0 ? dir / length : vec2d{0.0};
    }

    /// Above 0 on one side and below on the other
    [[nodiscard]] f64 side(vec2d p) const { return (dir.x * (p.y - from.y)) - (dir.y * (p.x - from.x)); }
    /// From the closest point of the line to this one
    [[nodiscard]] vec2d wayTo(vec2d p) const { return p - from - (dir * std::clamp(glm::dot(p - from, dir), 0.0, length)); }
    /// The part of the way from a to b until it meets the line. Infinite when it does not.
    [[nodiscard]] f64 partOf(vec2d a, vec2d b) const {
        const f64 side_a = side(a);
        const f64 side_b = side(b);
        if ((side_a < 0.0) == (side_b < 0.0)) {
            return inf<f64>();
        }
        const f64 ret = side_a / (side_a - side_b);
        const f64 at = glm::dot(glm::mix(a, b, ret) - from, dir);
        const f64 rounding = 1e-9 * (1.0 + length);
        return at >= -rounding && at <= length + rounding ? ret : inf<f64>();
    }
    [[nodiscard]] bool isBetween(vec2d a, vec2d b) const { return partOf(a, b) <= 1.0; }
};

struct Body {
    CircleBody* body;
    vec2d start;
    vec2d move;
    vec2d pos;
    f64 radius;
    f64 lightness;        // 1 / weight
    f64 range;            // It never gets farther away from its start. What is outside does not matter.
    vec2d home{0.0};      // Where it is when nobody pushes
    vec2d push_sum{0.0};  // In this round
    f64 push_count = 0.0;
    u32 first_wall = 0;  // In Crowd::contacts
    u32 last_wall = 0;
};

struct Crowd {
    std::vector<Body> bodies;  // By id
    f64 usual_radius = 0.0;
    SpatialGrid grid;
    std::vector<std::pair<u32, u32>> pairs;     // Bodies that can meet in this step
    std::vector<Line> lines;                    // The walls
    std::vector<std::pair<u32, u32>> contacts;  // Bodies, and walls that they can meet in this step

    void collect(std::span<CircleBody> list);
    void findPairs();
    void findContacts(std::span<const Wall> walls);
    [[nodiscard]] auto wallsOf(const Body& b) const {
        return std::span{contacts}.subspan(b.first_wall, b.last_wall - b.first_wall) |
               std::views::transform([this](const auto& contact) -> const Line& { return lines[contact.second]; });
    }
    [[nodiscard]] bool isFree(const Body& b, vec2d from, vec2d to) const {
        return std::ranges::none_of(wallsOf(b), [&](const Line& wall) { return wall.isBetween(from, to); });
    }
    [[nodiscard]] vec2d walk(const Body& b, vec2d from, vec2d to) const;
    void walkAll();
    bool pushAll();
};

bool usable(const CircleBody& b) {
    const vec4f numbers{b.pos, b.move};
    if (glm::all(glm::lessThanEqual(glm::abs(numbers), vec4f{LARGEST})) && b.radius >= 0.0F && b.radius <= LARGEST && b.weight > 0.0F) {
        return true;
    }
    MLE_W_EVERY(1s, "separate(): the body {} at {}, with a move of {}, a radius of {} and a weight of {}, is left out", b.id, b.pos, b.move, b.radius,
                b.weight);
    return false;
}

bool usable(const Wall& wall) {
    if (glm::all(glm::lessThanEqual(glm::abs(vec4f{wall.from, wall.to}), vec4f{LARGEST}))) {
        return true;
    }
    MLE_W_EVERY(1s, "separate(): the wall from {} to {} is left out, only numbers up to {} are allowed", wall.from, wall.to, LARGEST);
    return false;
}

void Crowd::collect(std::span<CircleBody> list) {
    bodies.clear();
    for (CircleBody& b : list) {
        if (usable(b)) {
            const vec2d pos{b.pos};
            bodies.push_back({.body = &b, .start = pos, .move = vec2d{b.move}, .pos = pos, .radius = b.radius, .lightness = 1.0 / b.weight, .range = 0.0});
        }
    }
    std::ranges::sort(bodies, {}, [](const Body& b) { return b.body->id; });
    usual_radius = 0.0;
    for (const Body& b : bodies) {
        usual_radius += b.radius / as<f64>(bodies.size());
    }
    for (Body& b : bodies) {
        b.range = glm::length(b.move) + b.radius + usual_radius;
    }
}

void Crowd::findPairs() {
    grid.clear(as<f32>(std::max(3.0 * usual_radius, 1e-6)));
    pairs.clear();
    for (u32 i = 0; i < bodies.size(); ++i) {
        const CircleBody& body = *bodies[i].body;
        // Their moves may bring them together, and others may push them.
        const auto radius = as<f32>(bodies[i].range - (0.75 * usual_radius));
        // Thousands may start in one place. The first pushes do not need all of them, only far more than have room there.
        const f64 size = 1.0 + (body.radius / usual_radius);
        f64 room = 64.0 * size * size;
        grid.overlap({body.pos, radius}, 1, [&](const SpatialGrid::Thing& thing) {
            const CircleBody& other = *bodies[thing.id].body;
            if ((body.stops_at & other.layers) != 0 && (other.stops_at & body.layers) != 0) {
                pairs.emplace_back(i, as<u32>(thing.id));
                room -= glm::distance(body.pos, other.pos) < body.radius + other.radius ? 1.0 : 0.0;
            }
            return room > 0.0;
        });
        grid.set({.id = i, .pos = body.pos, .radius = radius});
    }
}

void Crowd::findContacts(std::span<const Wall> walls) {
    lines.clear();
    contacts.clear();
    for (const Wall& wall : walls) {
        if (!usable(wall)) {
            continue;
        }
        const auto index = as<u32>(lines.size());
        lines.emplace_back(wall);
        grid.along(wall.from, wall.to, as<f32>(0.8 * usual_radius), 1, [&](const SpatialGrid::Thing& thing, f32 /*distance*/) {
            const Body& b = bodies[thing.id];
            const bool can_move = b.lightness > 0.0 || b.move != vec2d{0.0};
            if (can_move && (b.body->stops_at & wall.layers) != 0) {
                contacts.emplace_back(as<u32>(thing.id), index);
            }
        });
    }
    std::ranges::sort(contacts);
    for (u32 i = 0; i < contacts.size(); ++i) {
        Body& b = bodies[contacts[i].first];
        b.first_wall = b.last_wall == 0 ? i : b.first_wall;
        b.last_wall = i + 1;
    }
}

/// For two in the same place
vec2d anyDirection(u64 a, u64 b) {
    RNG rng{(a * 0x9e3779b97f4a7c15ULL) ^ b};
    const vec2d v{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F)};
    return v / std::max(glm::length(v), 1e-9);
}

/// Shortens a move that ends in another body. Otherwise everybody in a heap would push those in the middle over each other.
void leaveRoom(Body& b, const Body& other) {
    const vec2d way = other.start - b.start;
    const f64 along = glm::dot(way, b.move);
    if (along <= 0.0) {
        return;
    }
    const f64 reach = b.radius + other.radius;
    const f64 outside2 = glm::dot(way, way) - (reach * reach);
    f64 touches = 0.0;  // The part of the move until they touch
    if (outside2 > 0.0) {
        const f64 length2 = glm::dot(b.move, b.move);
        const f64 root = (along * along) - (outside2 * length2);
        touches = root > 0.0 ? (along - std::sqrt(root)) / length2 : 1.0;
        if (touches >= 1.0) {
            return;
        }
    }
    const vec2d normal = glm::normalize(way - (b.move * touches));
    // Light ones do not stop a heavy one. When both are infinite this is 1.
    const f64 share = std::min(1.0, b.lightness / other.lightness);
    b.move -= normal * (std::max(0.0, glm::dot(b.move, normal)) * (1.0 - touches) * share);
}

/// Where a body comes to on its way, in front of all walls. It slides along them.
vec2d Crowd::walk(const Body& b, vec2d from, vec2d to) const {
    bool is_free = false;
    for (int i = 0; i < ROUNDS && !is_free; ++i) {
        is_free = true;
        for (const Line& wall : wallsOf(b)) {
            const vec2d way = wall.wayTo(to);
            const f64 distance = glm::length(way);
            const vec2d normal = vec2d{-wall.dir.y, wall.dir.x} * (wall.side(from) < 0.0 ? -1.0 : 1.0);
            if (wall.isBetween(from, to)) {
                to += normal * (b.radius + std::abs(wall.side(to)));
            } else if (distance < b.radius * 0.999999) {
                to += (distance > 0.0 ? way / distance : normal) * (b.radius - distance);
            } else {
                continue;
            }
            is_free = false;
        }
    }
    // When a place between walls is too narrow: rather no step than one through a wall.
    return (is_free || isFree(b, from, to)) && glm::distance(to, b.start) <= b.range ? to : from;
}

void Crowd::walkAll() {
    // Twice, because a way around one body may end in the next one.
    for (int i = 0; i < 2; ++i) {
        for (const auto& [a, b] : pairs) {
            leaveRoom(bodies[a], bodies[b]);
            leaveRoom(bodies[b], bodies[a]);
        }
    }
    for (Body& b : bodies) {
        // In small parts, so it follows the walls on a long way.
        const auto parts = as<int>(std::min(MAX_PARTS, 1.0 + (glm::length(b.move) / b.radius)));
        for (int i = 0; i < parts; ++i) {
            b.pos = walk(b, b.pos, b.pos + (b.move / as<f64>(parts)));
        }
        b.home = b.pos;
    }
}

/// All at the same time, so nobody is favoured. False when there is nothing to do.
bool Crowd::pushAll() {
    bool is_done = true;
    for (const auto& [index_a, index_b] : pairs) {
        Body& a = bodies[index_a];
        Body& b = bodies[index_b];
        const vec2d way = a.pos - b.pos;
        const f64 distance2 = glm::dot(way, way);
        const f64 reach = a.radius + b.radius;
        const f64 enough = reach * (1.0 - MAX_OVERLAP);
        const f64 lightness = a.lightness + b.lightness;
        if (distance2 >= enough * enough || lightness == 0.0) {
            continue;
        }
        const f64 distance = std::sqrt(distance2);
        const vec2d normal = distance > 0.0 ? way / distance : anyDirection(a.body->id, b.body->id);
        const vec2d push = normal * (((reach * (1.0 - GOOD_OVERLAP)) - distance) / lightness);
        a.push_sum += push * a.lightness;
        b.push_sum -= push * b.lightness;
        ++a.push_count;
        ++b.push_count;
        is_done = false;
    }
    for (Body& b : bodies) {
        if (b.push_count == 0.0) {
            continue;
        }
        // From all sides the sum is too much, and they would shake.
        vec2d to = b.pos + (b.push_sum * std::min(1.0, MOST_PUSHES / b.push_count));
        const f64 distance = glm::distance(b.home, to);
        if (distance > usual_radius) {
            to = b.home + ((to - b.home) * (usual_radius / distance));
        }
        b.pos = walk(b, b.pos, to);
        b.push_sum = {0.0, 0.0};
        b.push_count = 0.0;
    }
    return !is_done;
}
}  // namespace

void separate(std::span<CircleBody> bodies, std::span<const Wall> walls) {
    thread_local Crowd crowd;  // Keeps its memory
    crowd.collect(bodies);
    crowd.findPairs();
    crowd.findContacts(walls);
    crowd.walkAll();
    for (int i = 0; i < ROUNDS && crowd.pushAll(); ++i) {
    }
    for (const Body& b : crowd.bodies) {
        // In a sharp corner far away from 0 the rounding could bring it through a wall. Then it stays where it was.
        if (const vec2f pos{b.pos}; crowd.isFree(b, b.pos, pos)) {
            b.body->pos = pos;
        }
    }
}

f32 freeWay(vec2f from, vec2f to, std::span<const Wall> walls, u32 layers) {
    f64 ret = 1.0;
    for (const Wall& wall : walls) {
        if ((wall.layers & layers) != 0) {
            ret = std::min(ret, Line{wall}.partOf(from, to));
        }
    }
    return as<f32>(ret);
}
}  // namespace mle
