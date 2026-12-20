#include "Land.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr i32 PIECE = 16;       // Cells on each side of a piece
constexpr f32 SLOPE = 2.2F;     // Meters from a plot to the land around it
constexpr f32 EDGE = 5.0F;      // Nobody can change land this close to the end of the field, because the sea outside has a flat ground.
constexpr f32 WORLD = 260.0F;   // Meters from the middle to where the sea ends
constexpr f32 RETURNS = 25.0F;  // Meters per second
constexpr f32 SETTLES = 1.5F;   // Seconds that a corner needs for it
constexpr f32 DRY_LAND = 0.3F;  // No wave comes that high.

f32 smooth(f32 t) {
    t = std::clamp(t, 0.0F, 1.0F);
    return t * t * (3.0F - (2.0F * t));
}

f32 distanceTo(vec4f way, vec2f pos) {
    const vec2f from{way.x, way.y};
    const vec2f along = vec2f{way.z, way.w} - from;
    const f32 length2 = std::max(glm::dot(along, along), 1e-6F);
    return glm::distance(pos, from + (along * std::clamp(glm::dot(pos - from, along) / length2, 0.0F, 1.0F)));
}

/// The two triangles of each cell, cut like those of a Heightfield
std::vector<u16> cells(i32 count) {
    std::vector<u16> ret;
    ret.reserve(as<usize>(count * count) * 6);
    for (i32 y = 0; y < count; ++y) {
        for (i32 x = 0; x < count; ++x) {
            const i32 a = x + (y * (count + 1));
            const i32 above = a + count + 1;
            for (const i32 i : {a, a + 1, above + 1, a, above + 1, above}) {
                ret.push_back(as<u16>(i));
            }
        }
    }
    return ret;
}
}  // namespace

Land::Land(const Place& place) :
    land_(Assets::i().material("materials/land")),
    sea_(Assets::i().material("materials/sea")),
    side_(as<i32>(std::lround(std::sqrt(as<f64>(place.hills.heights.size()))))),
    first_(place.hills.heights),
    made_(first_),
    trodden_(first_.size()) {
    const f32 cell = place.hills.cell;
    field_ = Heightfield{{.origin = vec2f{-0.5F * as<f32>(side_ - 1) * cell}, .cell = cell, .size = vec2u{as<u32>(side_)}}, first_};
    for (const Place::Thing& thing : place.things) {
        if (thing.plot > 0.0F) {
            plots_.push_back({.pos = thing.pos(), .radius = thing.plot});
        }
    }
    const f32 half = place.hills.way_width / 2.0F;
    for (i32 y = 0; y < side_; ++y) {
        for (i32 x = 0; x < side_; ++x) {
            const vec2f pos = field_.cornerPos({x, y});
            f32 much = 0.0F;
            for (const vec4f& way : place.hills.ways) {
                much = std::max(much, 1.0F - smooth((distanceTo(way, pos) - (half * 0.4F)) / half));
            }
            for (const Plot& plot : plots_) {
                much = std::max(much, 0.8F * (1.0F - smooth((glm::distance(plot.pos, pos) - (plot.radius * 0.75F)) / (plot.radius * 0.5F))));
            }
            trodden_[numberOf({x, y})] = as<u8>(std::lround(much * 255.0F));
        }
    }
    const auto count = as<usize>((side_ - 1 + PIECE - 1) / PIECE);
    pieces_.resize(count * count);
    touch({0, 0, side_, side_});
    settle();
}

f32 Land::trodden(vec2f pos) const {
    const vec2i corner{glm::round((pos - field_.info().origin) / field_.info().cell)};
    const bool is_inside = glm::all(glm::greaterThanEqual(corner, vec2i{0})) && glm::all(glm::lessThan(corner, vec2i{side_}));
    return is_inside ? as<f32>(trodden_[numberOf(corner)]) / 255.0F : 0.0F;
}

std::optional<vec3f> Land::under(const Ray3f& ray) const {
    const auto land = field_.raycast(ray);
    const f32 down = -ray.direction().z;
    const f32 sea = down > 1e-4F ? ray.origin().z / down : std::numeric_limits<f32>::infinity();
    const f32 distance = std::min(land.value_or(sea), sea);
    return std::isfinite(distance) && distance >= 0.0F ? std::optional{ray.at(distance)} : std::nullopt;
}

void Land::touch(const Recti& corners) {
    if (dirty_) {
        dirty_->expand(corners.pos());
        dirty_->expand(corners.max());
    } else {
        dirty_ = corners;
    }
}

void Land::around(vec2f at, f32 radius, const auto& change) {
    const Recti corners = field_.cornersIn({at - radius, vec2f{2.0F * radius}});
    if (corners.width() <= 0 || corners.height() <= 0) {
        return;
    }
    const f32 end = as<f32>(side_ - 1) * field_.info().cell / 2.0F;
    for (i32 y = corners.pos().y; y < corners.max().y; ++y) {
        for (i32 x = corners.pos().x; x < corners.max().x; ++x) {
            const vec2f pos = field_.cornerPos({x, y});
            const f32 way = glm::distance(pos, at) / radius;
            const f32 to_edge = end - std::max(std::abs(pos.x), std::abs(pos.y));
            const f32 much = way < 1.0F ? (1.0F - (way * way)) * (1.0F - (way * way)) * smooth(to_edge / EDGE) : 0.0F;
            if (much > 0.0F) {
                change(numberOf({x, y}), much);
            }
        }
    }
    touch(corners);
}

void Land::pull(vec2f at, f32 radius, f32 up) {
    around(at, radius, [&](usize i, f32 much) { made_[i] = std::clamp(made_[i] + (up * much), BOTTOM, TOP); });
}

void Land::flatten(vec2f at, f32 radius, f32 height, f32 part) {
    around(at, radius, [&](usize i, f32 much) { made_[i] = std::lerp(made_[i], height, std::min(part * much, 1.0F)); });
}

void Land::restoreSome(f32 dt) {
    if (!restores_) {
        return;
    }
    const f32 now = *restores_ + dt;
    restores_ = now;
    // Like a wave from the middle. Behind it, everybody can work on the land again.
    bool goes_on = false;
    for (i32 y = 0; y < side_; ++y) {
        for (i32 x = 0; x < side_; ++x) {
            const usize i = numberOf({x, y});
            const f32 since = now - (glm::length(field_.cornerPos({x, y})) / RETURNS);
            goes_on = goes_on || since < SETTLES;
            const f32 left = first_[i] - made_[i];
            if (since > 0.0F && since < SETTLES + dt && left != 0.0F) {
                const bool is_there = since >= SETTLES || std::abs(left) < 0.005F;
                made_[i] = is_there ? first_[i] : made_[i] + (left * (1.0F - std::exp2(-dt / 0.12F)));
                touch({x, y, 1, 1});
            }
        }
    }
    if (!goes_on) {
        restores_.reset();
    }
}

f32 Land::averageOf(const Plot& plot) const {
    f32 sum = 0.0F;
    f32 count = 0.0F;
    const Recti corners = field_.cornersIn({plot.pos - plot.radius, vec2f{2.0F * plot.radius}});
    for (i32 y = corners.pos().y; y < corners.max().y; ++y) {
        for (i32 x = corners.pos().x; x < corners.max().x; ++x) {
            if (glm::distance(field_.cornerPos({x, y}), plot.pos) <= plot.radius) {
                sum += made_[numberOf({x, y})];
                count += 1.0F;
            }
        }
    }
    return std::max(sum / std::max(count, 1.0F), DRY);
}

void Land::settle() {
    if (!dirty_) {
        return;
    }
    Recti corners = *dirty_;
    for (Plot& plot : plots_) {
        if (const f32 height = averageOf(plot); height != plot.height) {
            plot.height = height;
            const f32 reach = plot.radius + SLOPE;
            corners.expand(field_.cornersIn({plot.pos - reach, vec2f{2.0F * reach}}));
        }
    }
    dirty_.reset();
    std::vector<f32> heights;
    for (i32 y = corners.pos().y; y < corners.max().y; ++y) {
        for (i32 x = corners.pos().x; x < corners.max().x; ++x) {
            f32 height = made_[numberOf({x, y})];
            for (const Plot& plot : plots_) {
                const f32 way = (glm::distance(field_.cornerPos({x, y}), plot.pos) - plot.radius) / SLOPE;
                height = way < 1.0F ? std::lerp(plot.height, height, smooth(way)) : height;
            }
            heights.push_back(height);
        }
    }
    field_.set(corners, heights);
    changed_ = Rectf{field_.cornerPos(corners.pos()), vec2f{corners.size() - 1} * field_.info().cell};
    const f32 cell = field_.info().cell;
    changed_->expandTBLR(cell, cell, cell, cell);  // The triangles beside them
    // A normal needs the corners around it, so the pieces beside them change too.
    const i32 count = (side_ - 1 + PIECE - 1) / PIECE;
    const vec2i from = glm::max((corners.pos() - 2) / PIECE, 0);
    const vec2i to = glm::min((corners.max() + 1) / PIECE, count - 1);
    for (i32 y = from.y; y <= to.y; ++y) {
        for (i32 x = from.x; x <= to.x; ++x) {
            makePiece({x, y});
        }
    }
}

LiveMesh::Point Land::seaPoint(vec3f pos, f32 depth) const {
    const Look look = look_.value_or(Look{});
    // What its shader wants to know, see surfaces/sea.frag
    return {.pos = pos, .uv = {depth, look.waves}, .color = look.color.withA(look.foam)};
}

void Land::makePiece(vec2i number) {
    static const std::vector<u16> TRIANGLES = cells(PIECE);
    const f32 cell = field_.info().cell;
    const auto heights = field_.heights();
    const auto height = [&](vec2i corner) { return heights[numberOf(glm::clamp(corner, 0, side_ - 1))]; };
    std::vector<LiveMesh::Point> land;
    std::vector<LiveMesh::Point> sea;
    bool is_wet = false;
    for (i32 y = 0; y <= PIECE; ++y) {
        for (i32 x = 0; x <= PIECE; ++x) {
            const vec2i corner = glm::min((number * PIECE) + vec2i{x, y}, side_ - 1);
            const vec3f pos{field_.cornerPos(corner), height(corner)};
            const vec2f rises{height(corner + vec2i{1, 0}) - height(corner - vec2i{1, 0}), height(corner + vec2i{0, 1}) - height(corner - vec2i{0, 1})};
            land.push_back({.pos = pos,
                            .normal = glm::normalize(vec3f{-rises / (2.0F * cell), 1.0F}),
                            .color = Color::WHITE.withA(as<f32>(trodden_[numberOf(corner)]) / 255.0F)});
            sea.push_back(seaPoint({pos.x, pos.y, 0.0F}, -pos.z));
            is_wet = is_wet || pos.z < DRY_LAND;
        }
    }
    const i32 count = (side_ - 1 + PIECE - 1) / PIECE;
    Piece& piece = pieces_[as<usize>(number.x + (number.y * count))];
    piece.land = std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Land", .material = land_, .points = land, .indices = TRIANGLES});
    piece.sea = nullptr;
    if (is_wet && look_) {
        piece.sea = std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Sea", .material = sea_, .points = sea, .indices = TRIANGLES});
    }
}

void Land::makeOutside() {
    // All the way around, with the corners of the field on one side, so there are no gaps.
    const i32 last = side_ - 1;
    const f32 end = as<f32>(last) * field_.info().cell / 2.0F;
    std::vector<LiveMesh::Point> sea;
    std::vector<LiveMesh::Point> ground;
    std::vector<u16> triangles;
    for (i32 i = 0; i <= 4 * last; ++i) {
        const i32 along = i % last;
        const std::array corners{vec2i{along, 0}, vec2i{last, along}, vec2i{last - along, last}, vec2i{0, last - along}};
        const vec2f inner = field_.cornerPos(corners.at(as<usize>(i / last) % corners.size()));
        for (const vec2f pos : {inner, inner * (WORLD / end)}) {
            sea.push_back(seaPoint({pos, 0.0F}, -BOTTOM));
            ground.push_back({.pos = {pos, BOTTOM}, .color = Color::WHITE.withA(0.0F)});
        }
        if (i > 0) {
            const i32 a = 2 * (i - 1);
            for (const i32 k : {a, a + 1, a + 3, a, a + 3, a + 2}) {
                triangles.push_back(as<u16>(k));
            }
        }
    }
    outside_.sea = std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Far sea", .material = sea_, .points = sea, .indices = triangles});
    if (!outside_.land) {
        outside_.land = std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Far ground", .material = land_, .points = ground, .indices = triangles});
    }
}

void Land::step(f32 dt, Params::Land& params) {
    changed_.reset();
    restoreSome(dt);
    if (const Look look{.waves = params.waves.get(), .foam = params.foam.get(), .color = params.sea.get()}; look_ != look) {
        look_ = look;
        makeOutside();
        touch({0, 0, side_, side_});
    }
    settle();
}

void Land::show(SceneView& view) const {
    const auto add = [&view](const LiveMeshPtr& live, bool is_ground) {
        if (live) {
            view.models.push_back({.live = live, .occluder = is_ground ? OCCLUDER_SOLID : OCCLUDER_NONE, .is_ground = is_ground, .order = is_ground ? 0 : -1});
        }
    };
    add(outside_.land, true);
    add(outside_.sea, false);
    for (const Piece& piece : pieces_) {
        add(piece.land, true);
        add(piece.sea, false);
    }
}
}  // namespace showcase
