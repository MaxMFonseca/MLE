#include "Lake.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include "mle/assets/Assets.h"

namespace showcase {
namespace {
constexpr f32 FAST = 2.2F;      // Of the waves, in meters per second
constexpr f32 CALMS = 1.6F;     // Seconds until a third of a wave is left
constexpr f32 GLOWS = 1.9F;     // The same for the light
constexpr i32 BLOCK = 4;        // Corners on each side of a part with a light of its own
constexpr f32 STIRRED = 0.05F;  // Meters per second. Slower water does not glow.
constexpr f32 DEEP = 0.04F;     // Who stands in less water moves none of it.
}  // namespace

Lake::Lake(const Heightfield& ground) :
    water_(Assets::i().material("materials/lake")) {
    // As large as what is below 0
    Rectf area{{0.0F, 0.0F}, {0.0F, 0.0F}};
    bool is_first = true;
    const auto& info = ground.info();
    for (u32 y = 0; y < info.size.y; ++y) {
        for (u32 x = 0; x < info.size.x; ++x) {
            const vec2f pos = ground.cornerPos({x, y});
            if (ground.height(pos) < 0.0F) {
                area = is_first ? Rectf{pos, vec2f{0.0F}} : area;
                area.expand(pos);
                is_first = false;
            }
        }
    }
    origin_ = area.pos() - info.cell;
    size_ = vec2i{glm::ceil((area.size() + (2.0F * info.cell)) / CELL)} + 1;
    corners_.resize(as<usize>(size_.x) * as<usize>(size_.y));
    pull_.resize(corners_.size());
    for (i32 y = 0; y < size_.y; ++y) {
        for (i32 x = 0; x < size_.x; ++x) {
            corners_[numberOf({x, y})].depth = -ground.height(posOf({x, y}));
        }
    }
    for (i32 y = 0; y + 1 < size_.y; ++y) {
        for (i32 x = 0; x + 1 < size_.x; ++x) {
            const usize a = numberOf({x, y});
            const usize d = numberOf({x, y + 1});
            if (std::max({corners_[a].depth, corners_[a + 1].depth, corners_[d].depth, corners_[d + 1].depth}) > 0.0F) {
                for (const usize i : {a, a + 1, d + 1, a, d + 1, d}) {
                    triangles_.push_back(as<u16>(i));
                }
            }
        }
    }
    blocks_size_ = (size_ + BLOCK - 1) / BLOCK;
    for (i32 y = 0; y < blocks_size_.y; ++y) {
        for (i32 x = 0; x < blocks_size_.x; ++x) {
            blocks_.push_back({.middle = posOf(vec2i{x, y} * BLOCK) + (0.5F * as<f32>(BLOCK - 1) * CELL)});
        }
    }
    points_.resize(corners_.size());
    makeMesh();
}

bool Lake::isWet(vec2f pos) const {
    const vec2i corner{glm::round((pos - origin_) / CELL)};
    const bool is_inside = glm::all(glm::greaterThanEqual(corner, vec2i{0})) && glm::all(glm::lessThan(corner, size_));
    return is_inside && corners_[numberOf(corner)].depth > DEEP;
}

f32 Lake::glowAt(vec2f pos) const {
    const vec2i corner{glm::round((pos - origin_) / CELL)};
    const bool is_inside = glm::all(glm::greaterThanEqual(corner, vec2i{0})) && glm::all(glm::lessThan(corner, size_));
    return is_inside ? corners_[numberOf(corner)].glow : 0.0F;
}

void Lake::push(vec2f at, f32 radius, f32 much) {
    const vec2i first = glm::max(vec2i{glm::floor((at - (2.0F * radius) - origin_) / CELL)}, vec2i{0});
    const vec2i last = glm::min(vec2i{glm::ceil((at + (2.0F * radius) - origin_) / CELL)}, size_ - 1);
    for (i32 y = first.y; y <= last.y; ++y) {
        for (i32 x = first.x; x <= last.x; ++x) {
            const vec2f way = (posOf({x, y}) - at) / radius;
            Corner& corner = corners_[numberOf({x, y})];
            if (corner.depth > 0.0F) {
                corner.speed -= much * 0.1F * std::exp(-2.0F * glm::dot(way, way));
            }
        }
    }
}

void Lake::flow(f32 dt) {
    const auto width = as<usize>(size_.x);
    f32 sum = 0.0F;
    f32 count = 0.0F;
    for (i32 y = 1; y + 1 < size_.y; ++y) {
        for (i32 x = 1; x + 1 < size_.x; ++x) {
            const usize i = numberOf({x, y});
            const f32 height = corners_[i].height;
            const auto pull = [&](usize k) { return corners_[k].depth > 0.0F ? corners_[k].height - height : 0.0F; };  // At the shore a wave comes back.
            // With those across the corner, or a round wave would become a square.
            const f32 beside = pull(i - 1) + pull(i + 1) + pull(i - width) + pull(i + width);
            const f32 across = pull(i - width - 1) + pull(i - width + 1) + pull(i + width - 1) + pull(i + width + 1);
            pull_[i] = ((4.0F * beside) + across) / 6.0F;
        }
    }
    for (usize i = 0; i < corners_.size(); ++i) {
        Corner& corner = corners_[i];
        if (corner.depth <= 0.0F) {
            continue;
        }
        corner.speed += pull_[i] * (FAST * FAST * dt / (CELL * CELL));
        corner.speed *= std::exp(-dt / CALMS);
        corner.height += corner.speed * dt;
        sum += corner.height;
        count += 1.0F;
    }
    const f32 average = sum / std::max(count, 1.0F);
    for (Corner& corner : corners_) {
        if (corner.depth > 0.0F) {
            corner.height -= average;  // No water comes or goes.
            // It glows where it is stirred. Small waves far away do nothing.
            corner.glow = std::min(corner.glow + (std::max(std::abs(corner.speed) - STIRRED, 0.0F) * 16.0F * dt), 1.0F) * std::exp(-dt / GLOWS);
        }
    }
}

void Lake::step(f32 dt, const Heightfield& ground, vec2f player, const Heart& heart, Params::Cave& params) {
    const vec2f way = player - player_;
    const f32 fast = glm::length(way) / dt;
    const f32 speed = std::min(fast, 8.0F);
    player_ = player;
    // Nobody is as fast as 20, so then the player was put somewhere else.
    if (ground.height(player) < -DEEP && fast > 0.2F && fast < 20.0F) {
        push(player + (way / dt * 0.05F), 0.4F, speed * 1.9F * dt * 10.0F);
    }
    drops_.clear();
    until_drop_ -= dt;
    if (until_drop_ <= 0.0F) {
        until_drop_ = rng_.rngf(0.7F, 3.0F);
        const vec2f at = origin_ + (vec2f{size_ - 1} * CELL * vec2f{rng_.rngf(0.1F, 0.9F), rng_.rngf(0.1F, 0.9F)});
        if (isWet(at)) {
            push(at, 0.35F, 8.0F);
            drops_.push_back(at);
        }
    }
    flow(dt);
    // When the light comes back it runs over the water.
    for (i32 y = 0; y < size_.y; ++y) {
        for (i32 x = 0; x < size_.x; ++x) {
            const vec2f pos = posOf({x, y});
            Corner& corner = corners_[numberOf({x, y})];
            corner.glow *= heart.light(pos);
            corner.glow = std::max(corner.glow, 0.9F * heart.flash(pos));
        }
    }
    for (i32 y = 0; y < blocks_size_.y; ++y) {
        for (i32 x = 0; x < blocks_size_.x; ++x) {
            f32 light = 0.0F;
            for (i32 v = y * BLOCK; v < std::min((y + 1) * BLOCK, size_.y); ++v) {
                for (i32 u = x * BLOCK; u < std::min((x + 1) * BLOCK, size_.x); ++u) {
                    const Corner& corner = corners_[numberOf({u, v})];
                    light += corner.depth > 0.0F ? corner.glow : 0.0F;
                }
            }
            blocks_[as<usize>(x) + (as<usize>(y) * as<usize>(blocks_size_.x))].light.move(light * CELL * CELL * params.water.get());
        }
    }
    makeMesh();
}

void Lake::makeMesh() {
    const auto width = as<usize>(size_.x);
    for (i32 y = 0; y < size_.y; ++y) {
        for (i32 x = 0; x < size_.x; ++x) {
            const usize i = numberOf({x, y});
            const Corner& corner = corners_[i];
            const auto height = [&](usize k) { return corners_[k].depth > 0.0F ? corners_[k].height : corner.height; };
            const f32 left = x > 0 ? height(i - 1) : corner.height;
            const f32 right = x + 1 < size_.x ? height(i + 1) : corner.height;
            const f32 below = y > 0 ? height(i - width) : corner.height;
            const f32 above = y + 1 < size_.y ? height(i + width) : corner.height;
            points_[i] = {.pos = {posOf({x, y}), corner.height},
                          .normal = glm::normalize(vec3f{(left - right) / (2.0F * CELL), (below - above) / (2.0F * CELL), 1.0F}),
                          .uv = {corner.glow, corner.depth}};
        }
    }
    const vec2f end = posOf(size_ - 1);
    mesh_ = std::make_shared<const LiveMesh>(
        LiveMesh::CI{.name = "Lake", .material = water_, .points = points_, .indices = triangles_, .box = AABB{{origin_, -0.3F}, {end, 0.3F}}});
}

void Lake::show(SceneView& view, Params::Cave& params) const {
    view.models.push_back({.live = mesh_, .order = -1});
    view.models.back().colors[0] = Color::mix(Color::BLACK, params.water_color.get().toLinear(), std::min(params.water.get() / 4.0F, 1.0F)).toSRGB();
    if (params.mirror.get() > 0.0F) {
        view.mirror = Mirror{.place = AABB{{origin_, 0.0F}, {posOf(size_ - 1), 0.0F}}, .scale = params.mirror.get()};
    }
    const vec3f color{params.water_color.get().toLinear()};
    for (const Block& block : blocks_) {
        if (std::max(block.light.before, block.light.now) > 1e-3F) {
            Moving<GlowingLight> glow{
                GlowingLight{.center = {block.middle, 0.1F}, .half_width = 0.5F, .half_height = 0.1F, .intensity = color * block.light.before}};
            glow.now.intensity = color * block.light.now;
            view.glows.push_back(glow);
        }
    }
}
}  // namespace showcase
