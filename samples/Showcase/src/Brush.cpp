#include "Brush.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

#include "mle/assets/Assets.h"
#include "mle/audio/Audio.h"

namespace showcase {
namespace {
constexpr u32 PARTS = 96;     // Of the ring
constexpr f32 WIDTH = 0.09F;  // Of its line, in meters
constexpr f32 OVER = 0.06F;   // So far above the ground nothing of it goes through it.
}  // namespace

Brush::Brush() :
    material_(Assets::i().material("materials/ring")) {
}

void Brush::makeRing(const Land& land, vec2f at, f32 radius) {
    std::vector<LiveMesh::Point> points;
    std::vector<u16> triangles;
    for (u32 i = 0; i <= PARTS; ++i) {
        const f32 part = as<f32>(i) / as<f32>(PARTS);
        const f32 angle = (part * 2.0F * std::numbers::pi_v<f32>)+turn_;
        const vec2f way{std::cos(angle), std::sin(angle)};
        for (const f32 far : {radius - WIDTH, radius + WIDTH}) {
            const vec2f pos = at + (way * far);
            points.push_back({.pos = {pos, std::max(land.field().height(pos), 0.0F) + OVER}, .uv = {part * 12.0F, works_}});
        }
        if (i > 0) {
            const u32 a = 2 * (i - 1);
            for (const u32 k : {a, a + 1, a + 3, a, a + 3, a + 2}) {
                triangles.push_back(as<u16>(k));
            }
        }
    }
    ring_ = std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Ring", .material = material_, .points = points, .indices = triangles});
}

void Brush::step(f32 dt, Land& land, Params::Land& params) {
    const auto place = hand_.ray ? land.under(*hand_.ray) : std::nullopt;
    at_.reset();
    if (place && land.area().contains(vec2f{*place})) {
        at_.emplace(*place);
    }
    const bool works = at_ && (hand_.pulls || hand_.digs);
    works_ = std::clamp(works_ + (works ? dt / 0.12F : -dt / 0.3F), 0.0F, 1.0F);
    if (works_ > 0.0F && !earth_) {
        earth_ = Audio::i().start("show.earth");
    } else if (works_ <= 0.0F) {
        earth_.reset();
    }
    earth_.setGain(works_);
    if (!at_) {
        flattens_ = false;
        ring_ = nullptr;
        return;
    }

    const f32 radius = params.brush.get();
    const f32 before = land.field().height(*at_);
    const bool flattens = works && hand_.flattens;
    if (flattens && !std::exchange(flattens_, flattens)) {
        height_ = before;
    }
    flattens_ = flattens;
    if (flattens) {
        land.flatten(*at_, radius, height_, 1.0F - std::exp2(-dt * params.strength.get()));
    } else if (works) {
        land.pull(*at_, radius, params.strength.get() * dt * (hand_.pulls ? 1.0F : -1.0F));
    }
    since_splash_ += dt;
    if (before > 0.0F && before < 0.4F && works && !hand_.pulls && since_splash_ > 1.5F) {  // The sea is about to come in.
        since_splash_ = 0.0F;
        Audio::i().play("show.splash", {.pos = at_});
    }
    turn_ += dt * (0.15F + (1.5F * works_));
    makeRing(land, *at_, radius);
}

void Brush::show(SceneView& view) const {
    if (ring_) {
        view.models.push_back({.live = ring_, .occluder = OCCLUDER_NONE});
    }
}
}  // namespace showcase
