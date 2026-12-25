#include "Cascades.h"

#include <algorithm>
#include <cmath>

#include "CascadeProbe.h"
#include "Parallel.h"
#include "mle/core/Assert.h"

namespace mle::light {
using namespace cascades;

namespace {
/// The ground in the middle of the picture, in pixels since the camera was at 0. A renderer adds up the steps from picture to picture instead, so that
/// nothing moves when the camera comes closer.
vec2i groundMoved(const View& view) {
    const vec3f target = view.camera().target;
    return vec2i{glm::round(-view.projectDirection(target, {vec2f{target}, 0.0F}))};
}

Layout makeLayout(const Settings& settings, const Layout::CI& ci) {
    const auto ret = Layout::make(settings, ci);
    MLE_CHECK(ret.has_value(), "the cascades can't work with a picture of {}x{}", ci.visible.x, ci.visible.y);
    return *ret;
}
}  // namespace

Cascades::Cascades(const Settings& settings) :
    settings_(settings),
    grids_(settings.levels) {
}

void Cascades::render(const Inputs& in, const Scene& scene) {
    in_ = &in;
    const View& view = in.view;
    pictures_ = std::make_unique<CascadePictures>(in, scene,
                                                  makeLayout(settings_, {.visible = view.visible(), .guard = view.guard(), .ground_moved = groundMoved(view)}));
    for (u32 i = settings_.levels; i-- > 0;) {
        trace(i);
    }
}

void Cascades::trace(u32 level) {
    const Level& info = pictures_->layout().level[level];
    Grid& grid = grids_[level];
    grid = {};
    grid.probes.resize(info.probes());
    grid.rays.resize(level > 0 ? info.storedRays() : 0);
    grid.colors.resize(level > 0 ? 0 : info.probes());
    parallelFor(info.probes(), 16, [&](usize begin, usize end) {
        CascadeProbe worker{*in_, *pictures_, level, level + 1 < settings_.levels ? &grids_[level + 1] : nullptr};
        for (usize n = begin; n < end; ++n) {
            worker.trace(info.texelOf({n % info.size.x, n / info.size.x}, pictures_->layout().size));
            grid.probes[n] = worker.probe();
            if (level == 0) {
                grid.colors[n] = worker.colors();
            }
            for (u32 k = 0; k < info.dirs / 2 && level > 0; ++k) {
                grid.rays[(n * (info.dirs / 2)) + k] = worker.ray(k);
            }
        }
    });
}

vec3f Cascades::irradiance(vec2u pixel, vec3f normal) const {
    const Layout& layout = pictures_->layout();
    const Level& level = layout.level[0];
    const Grid& grid = grids_[0];
    const vec3f pos = in_->position(pixel);
    const vec2f place = (layout.toTexels(vec2f{pixel} + 0.5F) - vec2f{level.first} - 0.5F) / as<f32>(level.spacing);
    const vec2i first{glm::floor(place)};
    const vec2f part = place - vec2f{first};

    vec3f all{0.0F};
    f32 weights = 0.0F;
    const auto add = [&](vec2i corner, f32 near, f32 other_plane) {
        const vec2u index{glm::clamp(first + corner, vec2i{0}, vec2i{level.size} - 1)};
        const usize n = (as<usize>(index.y) * level.size.x) + index.x;
        const Probe& probe = grid.probes[n];
        const f32 same = std::max(0.0F, glm::dot(normal, probe.normal));
        const f32 off = std::abs(glm::dot(probe.normal, probe.pos - pos));
        const f32 weight = near * (other_plane + (std::exp(-OFF_PLANE * off) * same * same * same * same));
        const auto light = [&](vec3f n4) {
            const vec4f v{n4, 1.0F};
            return vec3f{glm::dot(grid.colors[n][0], v), glm::dot(grid.colors[n][1], v), glm::dot(grid.colors[n][2], v)};
        };
        // Far from the normal of the probe the light is a bad guess that can even be negative
        all += weight * glm::max(DARKEST * light(probe.normal), light(normal));
        weights += weight;
    };
    for (const vec2i corner : {vec2i{0, 0}, vec2i{1, 0}, vec2i{0, 1}, vec2i{1, 1}}) {
        const vec2f near = 1.0F - glm::abs(vec2f{corner} - part);
        add(corner, (near.x * near.y) + 1e-3F, 1e-5F);
    }
    // Small tops often have none of the four probes, but another one that is a bit further away
    if (const f32 alone = 1.0F - (weights / LONELY); alone > 0.0F) {
        for (i32 k = 0; k < 16; ++k) {
            const vec2i corner{(k % 4) - 1, (k / 4) - 1};
            const vec2f near = glm::max(vec2f{0.0F}, 1.0F - (0.5F * glm::abs(vec2f{corner} - part)));
            add(corner, alone * near.x * near.y, 0.0F);
        }
    }
    return all / weights;
}
}  // namespace mle::light
