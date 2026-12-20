#include "FogLight.h"

#include <algorithm>
#include <cmath>

#include "DirectLight.h"
#include "mle/core/CVar.h"

namespace mle {
namespace {
CVar<bool> setting_{
    "gfx.fog_light", true, "Fog has the light and the shadows of sun and lamps, and drifts. Off: it only has the light around it", {.saved = true}};

constexpr vec2u CELLS{FOG_CELLS * FOG_LAYERS_ROW, FOG_CELLS * (FOG_LAYERS / FOG_LAYERS_ROW) * FOG_LEVELS};
constexpr f32 FARTHEST = 120.0F;  // Behind that, it stays as it is there.

f32 cellOf(u32 level) {
    return level == 0 ? FOG_CELL : 4.0F * FOG_CELL;
}
/// From the eye to a place in the picture, -1 to 1, one unit deep. y goes up.
vec3f rayTo(const ViewData& view, vec2f place) {
    const vec2f edge = view.size * 0.5F / view.focal;
    return mat3f{view.view_inv} * vec3f{place * edge, -1.0F};
}
}  // namespace

vec3f FogLight::originOf(const ViewData& view, f32 ground, u32 level) {
    const f32 cell = cellOf(level);
    // In the middle of what is seen of the ground, up to where the cells would end
    const f32 farthest = 0.8F * cell * as<f32>(FOG_CELLS);
    vec2f middle{0.0F};
    for (const f32 y : {-1.0F, 1.0F}) {
        const vec3f ray = rayTo(view, {0.0F, y});
        const f32 level_way = glm::length(vec2f{ray});
        const f32 depth = ray.z < 0.0F ? std::max((ground - view.eye.z) / ray.z, 0.0F) : inf<f32>();
        const f32 way = std::min(depth * std::max(level_way, 1e-6F), farthest);
        middle += 0.5F * (vec2f{view.eye} + (level_way > 1e-6F ? vec2f{ray} / level_way * way : vec2f{0.0F}));
    }
    // Four of them are below the ground, for places that are a little lower.
    const vec3f corner{middle - (0.5F * cell * as<f32>(FOG_CELLS)), ground - (4.0F * cell)};
    return glm::round(corner / cell) * cell;
}

vec2f FogLight::depthsOf(const ViewData& view, f32 ground) {
    // Above this there are no more than traces of the mist. It can also be in valleys.
    const f32 top = view.fog.height + (7.0F * view.fog.fade);
    const f32 bottom = std::min(ground, view.fog.height) - 1.0F;
    vec2f ret{FARTHEST, 1.0F};
    for (const vec2f corner : {vec2f{-1, -1}, vec2f{1, -1}, vec2f{-1, 1}, vec2f{1, 1}}) {
        const f32 down = -rayTo(view, corner).z;
        const f32 above = view.eye.z - top;
        ret.x = std::min(ret.x, above > 0.0F ? (down > 0.0F ? above / down : FARTHEST) : 0.0F);
        ret.y = std::max(ret.y, down > 0.0F ? (view.eye.z - bottom) / down : FARTHEST);
    }
    const f32 near = view.fog.haze > 0.0F ? 0.0F : std::max(ret.x, 0.0F);
    const f32 far = std::clamp(ret.y, 2.0F, FARTHEST);
    return {std::min(near, 0.8F * far), far};
}

std::optional<FogAir> FogLight::draw(Graph& g, const In& in) {
    const ViewData& view = in.lights.view_;
    drift_ += vec2d{view.fog.wind} * as<f64>(std::max(in.time - time_, 0.0F));
    time_ = in.time;
    const bool has_fog = view.fog.density > 0.0F || view.fog.haze > 0.0F;
    if (!has_fog || !setting_.get()) {
        return {};
    }

    std::array<vec3f, FOG_LEVELS> origins{};
    for (u32 i = 0; i < FOG_LEVELS; ++i) {
        origins.at(i) = originOf(view, in.ground, i);
    }
    const auto cells = g.image("FogCells", {.format = Fmt::RGBA16F, .extent = CELLS});
    auto light = g.compute("Fog.Cells").write(cells);
    in.lights.sample(light);
    light.run([=, this, lights = in.lights, time = in.time](Pass& p) {
        p.view(lights.view(p));
        FogCellsPC pc{.origins = {}, .drift = drift_, .time = time, .dst = p.img(cells)};
        std::ranges::copy(origins, std::begin(pc.origins));
        p.dispatch(cells_, pc, p.groups(cells));
    });

    // As many for each size of the picture. Their light changes slowly, and there is nothing to see of them.
    constexpr f32 ROWS = 120.0F;
    const f32 pixels = std::max(view.size.y / ROWS, 2.0F);
    FogAir ret;
    ret.scale = view.size / pixels;
    ret.count = vec2u{glm::ceil(ret.scale)};
    const vec2f depths = depthsOf(view, in.ground);
    ret.near = depths.x;
    ret.far = depths.y;
    ret.volume = g.image("FogVolume", {.format = Fmt::RGBA16F, .extent = ret.count * vec2u{FOG_SLICES_ROW, FOG_SLICES / FOG_SLICES_ROW}});
    auto sum = g.compute("Fog.Volume").sample(cells).write(ret.volume);
    in.lights.sample(sum);
    sum.run([=, this, lights = in.lights](Pass& p) {
        p.view(lights.view(p));
        FogVolumePC pc{
            .origins = {}, .cells = p.tex(cells), .count = ret.count, .scale = ret.scale, .near = ret.near, .far = ret.far, .dst = p.img(ret.volume)};
        std::ranges::copy(origins, std::begin(pc.origins));
        p.dispatch(volume_, pc, Pass::Groups{ret.count});
    });
    return ret;
}
}  // namespace mle
