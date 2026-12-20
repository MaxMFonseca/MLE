#include "Cavern.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr i32 PIECE = 16;     // Cells on each side of a piece
constexpr f32 STEEP = 0.75F;  // Meters up on one meter of the way. Nobody goes there.
}  // namespace

Cavern::Cavern(const Place& place) :
    rock_(Assets::i().material("materials/rock")),
    cells_(as<i32>(std::lround(std::sqrt(as<f64>(place.hills.heights.size())))) - 1) {
    const f32 cell = place.hills.cell;
    field_ = Heightfield{{.origin = vec2f{-0.5F * as<f32>(cells_) * cell}, .cell = cell, .size = vec2u{as<u32>(cells_ + 1)}}, place.hills.heights};
    for (i32 y = 0; y < cells_; y += PIECE) {
        for (i32 x = 0; x < cells_; x += PIECE) {
            pieces_.push_back(piece({x, y}));
        }
    }
    dark_ = darkness();
    const auto climbs = [&](vec2f pos) {
        const vec3f normal = field_.normal(pos);
        return glm::length(vec2f{normal}) > STEEP * normal.z;
    };
    for (i32 y = 1; y < cells_; ++y) {
        for (i32 x = 1; x < cells_; ++x) {
            const vec2f pos = field_.cornerPos({x, y});
            const std::array<vec2f, 4> around{vec2f{cell, 0}, {-cell, 0}, {0, cell}, {0, -cell}};
            // Only the foot of a wall: behind it there is nobody.
            const bool is_foot = std::ranges::any_of(around, [&](vec2f way) { return !climbs(pos + (way * 1.5F)); });
            if (is_foot && climbs(pos + (vec2f{cell} * 0.25F)) && climbs(pos - (vec2f{cell} * 0.25F))) {
                walls_.push_back(pos);
            }
        }
    }
}

LiveMeshPtr Cavern::piece(vec2i first) const {
    std::vector<LiveMesh::Point> points;
    std::vector<u16> triangles;
    const vec2i last = glm::min(first + PIECE, vec2i{cells_});
    for (i32 y = first.y; y < last.y; ++y) {
        for (i32 x = first.x; x < last.x; ++x) {
            const auto corner = [&](vec2i at) {
                const vec2f pos = field_.cornerPos(at);
                return vec3f{pos, field_.height(pos)};
            };
            const vec3f a = corner({x, y});
            const vec3f b = corner({x + 1, y});
            const vec3f c = corner({x + 1, y + 1});
            const vec3f d = corner({x, y + 1});
            // Cut like the cells of a Heightfield. Broken rock has edges, so each side of a wall has points of its own. Where somebody walks it is worn smooth.
            for (const std::array<vec3f, 3>& side : {std::array{a, b, c}, std::array{a, c, d}}) {
                const vec3f normal = glm::normalize(glm::cross(side[1] - side[0], side[2] - side[0]));
                for (const vec3f& pos : side) {
                    const vec3f worn = field_.normal(vec2f{pos});
                    triangles.push_back(as<u16>(points.size()));
                    points.push_back({.pos = pos, .normal = glm::normalize(glm::mix(normal, worn, glm::smoothstep(0.7F, 0.9F, worn.z)))});
                }
            }
        }
    }
    return std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Rock", .material = rock_, .points = points, .indices = triangles});
}

LiveMeshPtr Cavern::darkness() const {
    constexpr f32 HIGH = 30.0F;
    const f32 side = 0.5F * as<f32>(cells_) * field_.info().cell;
    std::vector<LiveMesh::Point> points;
    std::vector<u16> triangles;
    const auto add = [&](const std::array<vec3f, 4>& corners) {
        const vec3f normal = glm::normalize(glm::cross(corners[1] - corners[0], corners[3] - corners[0]));
        for (const usize i : {0U, 1U, 2U, 0U, 2U, 3U}) {
            triangles.push_back(as<u16>(points.size()));
            points.push_back({.pos = corners.at(i), .normal = normal});
        }
    };
    const std::array<vec2f, 4> around{vec2f{-side, -side}, {-side, side}, {side, side}, {side, -side}};
    for (usize i = 0; i < around.size(); ++i) {
        const vec2f from = around.at(i);
        const vec2f to = around.at((i + 1) % around.size());
        add({vec3f{from, -1.0F}, vec3f{to, -1.0F}, vec3f{to, HIGH}, vec3f{from, HIGH}});
    }
    add({vec3f{around[0], HIGH}, vec3f{around[1], HIGH}, vec3f{around[2], HIGH}, vec3f{around[3], HIGH}});
    return std::make_shared<const LiveMesh>(
        LiveMesh::CI{.name = "Darkness", .material = Assets::i().material("materials/dark"), .points = points, .indices = triangles});
}

void Cavern::show(SceneView& view) const {
    view.models.push_back({.live = dark_, .occluder = OCCLUDER_NONE});
    for (const LiveMeshPtr& one : pieces_) {
        view.models.push_back({.live = one, .is_ground = true});
    }
}

void Cavern::addObstacles(std::vector<CircleBody>& bodies) const {
    for (const vec2f pos : walls_) {
        bodies.push_back({.id = bodies.size() + 1, .pos = pos, .radius = 0.4F, .weight = std::numeric_limits<f32>::infinity()});
    }
}
}  // namespace showcase
