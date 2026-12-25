#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#include "mle/assets/Assets.h"
#include "mle/core/CVar.h"
#include "mle/gpu/Gpu.h"
#include "mle/render/FramePacket.h"

namespace mle {
namespace {
CVar<GiQuality> indirect_setting_{
    "gfx.indirect_light", GiQuality::MEDIUM, "Light that things send to each other: LOW, MEDIUM or HIGH. OFF: it is the same everywhere", {.saved = true}};
}  // namespace

void GroundMotion::next(const ViewData& view, f32 ground) {
    const vec3f forward = -vec3f{view.view_inv[2]};
    const f32 distance = (ground - view.eye.z) / forward.z;
    if (!(distance > 0.0F) || !std::isfinite(distance)) {
        middle_.reset();
        return;
    }
    if (middle_) {
        const vec4f p = view.view_proj * vec4f{*middle_, 1.0F};
        const vec2f pixels = vec2f{p} / p.w * 0.5F * view.size;
        // After a jump nobody sees the old place any more, and very large numbers would stay in the sum for ever.
        if (p.w > 0.0F && glm::all(glm::lessThan(glm::abs(pixels), view.size))) {
            moved_ += pixels;
        }
    }
    distance_ = distance;
    middle_ = view.eye + (forward * distance);
}

Scene::Pipelines4 Scene::surfaces() {
    Pipelines4 ret;
    for (const u32 holes : {0U, 1U}) {
        for (const u32 two_sides : {0U, 1U}) {
            ret.at(holes).at(two_sides) = Pipelines::i().add<ScenePC>(GraphicsCI{
                .name = "Scene.Surface",
                .vert = "mle/shaders/scene.vert",
                .frag = "mle/shaders/scene.frag",
                .constants = {{"HOLES", holes}},
                .colors = GBuffer::colors(),
                .depth = GBuffer::DEPTH,
                .cull = two_sides != 0 ? Cull::NONE : Cull::BACK,
            });
        }
    }
    return ret;
}

Scene::Pipelines4 Scene::shadows() {
    Pipelines4 ret;
    for (const bool holes : {false, true}) {
        ret.at(holes ? 1 : 0)
            .fill(Pipelines::i().add<ScenePC>(GraphicsCI{
                .name = "Scene.Shadow",
                .vert = "mle/shaders/scene.vert",
                .frag = holes ? "mle/shaders/scene_shadow.frag" : "",
                .depth = Fmt::D32F,
                .depth_clamp = true,
            }));
    }
    return ret;
}

GiQuality Scene::wantedQuality() {
    return indirect_setting_.get();
}

void Scene::collect(const SceneView& scene, f32 alpha) {
    things_.clear();
    batches_.clear();
    for (const auto& thing : scene.models) {
        const Model* const model = thing.model.get();
        const mat4f to_world = thing.place.at(alpha).matrix();
        const AABB box = model->bounds().transformed(to_world);
        const vec3f size = box.size();
        if (model->skeleton() == nullptr && std::isfinite(size.x + size.y + size.z)) {
            things_.push_back({.model = model, .to_world = to_world, .box = box, .occluder = thing.occluder, .is_ground = thing.is_ground});
        }
    }
    std::ranges::sort(things_, {}, [](const Thing& thing) { return std::tuple{!thing.is_ground, thing.model}; });
}

Scene::Batches Scene::batches(std::span<const Thing> things, const mat4f& view_proj) {
    Batches ret{.first = batches_.size()};
    if (things.empty()) {
        return ret;
    }
    const Frustum seen{view_proj};
    const auto memory = Gpu::i().frame().alloc<SceneInstance>(things.size());
    ret.instances = memory.gpu;
    u32 count = 0;
    for (const Thing& thing : things) {
        if (!seen.intersects(thing.box)) {
            continue;
        }
        if (ret.count == 0 || batches_.back().model != thing.model) {
            batches_.push_back({.model = thing.model, .first = count});
            ++ret.count;
        }
        const mat4f rows = glm::transpose(thing.to_world * thing.model->geometry().to_model);
        memory.cpu[count++] = {.x = rows[0], .y = rows[1], .z = rows[2], .occluder = thing.occluder, .pad = {}};
        ++batches_.back().count;
    }
    return ret;
}

void Scene::draw(Pass& p, const Batches& batches, const Pipelines4& pipelines) const {
    for (const Batch& batch : std::span{batches_}.subspan(batches.first, batches.count)) {
        const Geometry& geometry = batch.model->geometry();
        p.indices(geometry.indices, 0, vk::IndexType::eUint16);
        for (const auto& submesh : geometry.mesh->submeshes) {
            const Material& material = batch.model->material(submesh.material);
            const bool holes = material.look().alpha == MaterialLook::Alpha::MASK;
            p.bind(pipelines.at(holes ? 1 : 0).at(material.look().both_sides ? 1 : 0), {.instances = batches.instances,
                                                                                        .positions = geometry.positions,
                                                                                        .attributes = geometry.attributes,
                                                                                        .materials = Assets::i().materials(),
                                                                                        .material = material.index(),
                                                                                        .pad = 0});
            const auto& lod = submesh.lods.front();
            p.drawIndexed(lod.indices, batch.count, geometry.first_index + lod.first_index, as<i32>(submesh.first_vertex), batch.first);
        }
    }
}

Scene::Out Scene::draw(Graph& g, const SceneView& scene, f32 alpha, vec2u size) {
    constexpr u32 GUARD = 16;  // In texels of the cascades. So far outside of the picture something still gives light and is in its way.
    if (const auto wanted = wantedQuality(); std::exchange(quality_, wanted) != wanted) {
        cascades_.setQuality(wanted);
    }
    const bool has_cascades = quality_ != GiQuality::OFF && cascades::isPossible(size);
    Out out;
    out.view = viewData(scene.camera.at(alpha),
                        {.visible = size, .guard = has_cascades ? GUARD * cascades::Layout::texelFor(size) : 0, .exposure = scene.exposure, .fog = scene.fog});
    ground_.next(out.view, scene.ground);
    collect(scene, alpha);
    const auto first_thing = std::ranges::find(things_, false, &Thing::is_ground);
    const std::span ground{things_.begin(), first_thing};
    const std::span others{first_thing, things_.end()};

    out.gbuffer = GBuffer{g, out.view};
    out.ground_depth = g.image("GroundDepth", {.format = GBuffer::DEPTH, .extent = out.gbuffer.depth.extent()});
    const auto surfaces = [&](Literal name, std::span<const Thing> things, const GraphLoad& load) {
        auto pass = g.graphics(name);
        out.gbuffer.draw(pass, load);
        pass.run([this, view = out.view, batches = batches(things, out.view.view_proj)](Pass& p) {
            p.view(view);
            draw(p, batches, surfaces_);
        });
    };
    surfaces("Scene.Ground", ground, Clear{});
    g.copy(out.gbuffer.depth, out.ground_depth);
    surfaces("Scene.Things", others, Keep{});

    std::optional<SunShadow> shadow;
    if (scene.day.sun_power > 0.0F) {
        shadow.emplace(g, out.view, SunShadow::CI{.sun_dir = scene.day.sun_dir, .heights = scene.heights});
        ViewData sun{};
        sun.view_proj = shadow->view_proj;
        g.graphics("Scene.Shadow").depth(shadow->map, Clear{}).run([this, sun, batches = batches(things_, sun.view_proj)](Pass& p) {
            p.view(sun);
            draw(p, batches, shadows_);
        });
    }
    const auto light = direct_.draw(
        g, {.gbuffer = out.gbuffer, .view = out.view, .day = scene.day, .lamps = scene.lamps, .shadow = shadow, .source = has_cascades, .ambient = false});
    out.lights = light.lights;
    out.lit = light.lit;

    std::optional<GraphImage> indirect;
    if (light.source) {
        const auto cascades = cascades_.draw(g, {.view = out.view,
                                                 .distance = ground_.distance(),
                                                 .ground_moved = ground_.moved(),
                                                 .sun_dir = SunShadow::direction(scene.day.sun_dir),
                                                 .sky = safeLight(scene.day.sky_color, scene.day.sky_power),
                                                 .far_ground = safeLight(scene.day.ground_color, scene.day.ground_power),
                                                 .lights = scene.lights,
                                                 .depth = out.gbuffer.depth,
                                                 .ground_depth = out.ground_depth,
                                                 .normal = out.gbuffer.normal,
                                                 .emission = out.gbuffer.emission,
                                                 .extra = out.gbuffer.extra,
                                                 .source = *light.source});
        indirect = cascades.transform([](const auto& c) { return c.light; });
    }
    auto pass = g.graphics("Indirect").color(out.lit, Keep{});
    out.gbuffer.sample(pass);
    out.lights.sample(pass);
    if (indirect) {
        pass.sample(*indirect);
    }
    pass.run([this, out, indirect](Pass& p) {
        ViewData view = out.lights.view(p);
        view.gbuffer = out.gbuffer.ids(p);
        p.view(view);
        p.bind(indirect_, {.light = indirect ? p.tex(*indirect) : 0});
        p.draw(3);
    });
    return out;
}

void Scene::add(Graph& g, const FramePacket& packet, GraphImage target) {
    const auto* const scene = packet.find<SceneView>();
    if (scene == nullptr) {
        return;
    }
    const auto out = draw(g, *scene, packet.alpha, Finish::innerSize(target.extent()));
    finish_.fog(g, out.lights, out.gbuffer.depth, out.lit);
    auto picture = finish_.develop(g, out.view, out.lit, scene->grading);
    picture = finish_.antialias(g, picture);
    picture = finish_.upscale(g, picture, target.extent());
    g.graphics("Scene.Picture").sample(picture).color(target, Keep{}).run([this, picture](Pass& p) {
        p.bind(picture_, {.picture = p.tex(picture)});
        p.draw(3);
    });
}
}  // namespace mle
