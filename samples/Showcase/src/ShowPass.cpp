#include "ShowPass.h"

#include <algorithm>
#include <span>

#include "mle/assets/Model.h"
#include "mle/game/GameClock.h"
#include "mle/gpu/Gpu.h"
#include "mle/render/FramePacket.h"

namespace showcase {
void ShowPass::add(Graph& g, const FramePacket& packet, GraphImage target) {
    const auto* const view = packet.find<SceneView>();
    const auto* const extras = packet.find<Extras>();
    if (view == nullptr || extras == nullptr) {
        return;
    }
    const f64 steps = std::max(as<f64>(packet.time.step) - 1.0 + as<f64>(packet.alpha), 0.0);
    auto out = scene_.draw(g, *view, packet.alpha, Finish::innerSize(target.extent()), steps / as<f64>(GameClock::STEPS_PER_SECOND), packet.time.at);
    scene_.drawAir(g, out);
    outlined_ = extras->outlined;
    auto picture = finish_.develop(g, out.view, out.lit, view->grading);
    if (extras->width > 0.0F && !outlined_.empty()) {
        finish_.outline(g, mask(g, out), std::span{&extras->outline, 1}, extras->width, picture);
    }
    scene_.drawWarnings(g, out, picture);
    picture = finish_.antialias(g, picture);
    picture = finish_.upscale(g, picture, target.extent());
    picture = finish_.blur(g, picture, extras->blur);
    g.graphics("Showcase.Picture").sample(picture).color(target, Keep{}).run([this, picture](Pass& p) {
        p.bind(picture_, {.picture = p.tex(picture)});
        p.draw(3);
    });
}

GraphImage ShowPass::mask(Graph& g, Scene::Out& out) {
    const auto solid = scene_.stillDepth(g, out).all;
    const vec2u size = solid.extent();
    const auto ret = g.image("Mask", {.format = Fmt::R8, .extent = size});
    const auto depth = g.image("MaskDepth", {.format = GBuffer::DEPTH, .extent = size});
    auto pass = g.graphics("Showcase.Mask").color(ret, Clear{}).depth(depth, Clear{}).sample(solid);
    pass.run([this, view = out.still, solid](Pass& p) {
        ViewData seen = view;
        seen.gbuffer.depth = p.tex(solid);
        p.view(seen);
        for (const Extras::Outlined& one : outlined_) {
            const Geometry& geometry = one.model->geometry();
            p.indices(geometry.indices, 0, vk::IndexType::eUint16);
            p.bind(mask_, {.to_picture = view.view_proj * one.place.matrix() * geometry.to_model, .positions = geometry.positions, .outline = 1, .pad = 0});
            for (const auto& submesh : geometry.mesh->submeshes) {
                const auto& lod = submesh.lods.front();
                p.drawIndexed(lod.indices, 1, geometry.first_index + lod.first_index, as<i32>(submesh.first_vertex), 0);
            }
        }
    });
    return ret;
}
}  // namespace showcase
