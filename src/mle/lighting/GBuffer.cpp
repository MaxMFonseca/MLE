#include "GBuffer.h"

#include <cmath>

namespace mle {
ViewData viewData(const Camera& camera, const ViewCI& ci) {
    const vec2f visible{glm::max(ci.visible, 1U)};
    const auto guard = as<f32>(ci.guard);
    const mat4f view = camera.fromWorld();
    const mat4f proj = camera.toPicture(visible, guard);
    const mat4f view_proj = proj * view;
    const mat4f view_inv = glm::inverse(view);
    return {
        .view = view,
        .view_proj = view_proj,
        .view_inv = view_inv,
        .view_proj_inv = view_inv * glm::inverse(proj),
        .still_view_proj = view_proj,
        .last_view_proj = view_proj,
        .shake = {},
        .eye = camera.pos,
        .near = camera.near,
        .size = visible + (2.0F * guard),
        .visible = visible,
        .guard = guard,
        .focal = visible.y * 0.5F / std::tan(camera.fov * 0.5F),
        .exposure = ci.exposure,
        .time = ci.time,
        .gbuffer = {},
        .lowest = -1e30F,
        .light = {},
        .fog = ci.fog.data(),
        .mirror = {},
    };
}

GBuffer::GBuffer(Graph& g, const ViewData& view) {
    const vec2u size{view.size};
    albedo = g.image("Albedo", {.format = ALBEDO, .extent = size});
    normal = g.image("Normal", {.format = NORMAL, .extent = size});
    emission = g.image("Emission", {.format = EMISSION, .extent = size});
    extra = g.image("Extra", {.format = EXTRA, .extent = size});
    depth = g.image("Depth", {.format = DEPTH, .extent = size});
}

void GBuffer::draw(PassBuilder<PassKind::GRAPHICS>& pass, const GraphLoad& load) const {
    pass.color(albedo, load).color(normal, load).color(emission, load).color(extra, load).depth(depth, load);
}

GBufferIds GBuffer::ids(const Pass& p) const {
    return {.albedo = p.tex(albedo), .normal = p.tex(normal), .emission = p.tex(emission), .extra = p.tex(extra), .depth = p.tex(depth)};
}
}  // namespace mle
