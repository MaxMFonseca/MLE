#include "RadianceCascades.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "mle/gpu/Gpu.h"

namespace mle {
using namespace cascades;

namespace {
/// Shaders have no endless numbers.
f32 finite(f32 v) {
    return std::min(v, 1e30F);
}

/// Lights that the picture lacks, or a part of them.
void addOutside(CascadeData& data, const RadianceCascades::In& in, const Layout& layout) {
    auto& found = data.outside;  // Those after the last one stay 0.
    u32 count = 0;
    const auto weaker = [](const CascadeOutsideData& a, const CascadeOutsideData& b) {
        return a.intensity.r + a.intensity.g + a.intensity.b > b.intensity.r + b.intensity.g + b.intensity.b;
    };
    for (const GlowingLight& light : in.lights) {
        const vec3f rel = light.center - in.view.eye;
        const f32 depth = glm::dot(rel, data.forward);
        if (!(depth > 1.0F)) {
            continue;
        }
        const vec2f px = (0.5F * in.view.size) + (vec2f{glm::dot(rel, data.right), -glm::dot(rel, data.up)} * (in.view.focal / depth));
        const vec2f place = layout.toTexels(px);
        const f32 radius = 0.775F * std::max(0.01F, light.half_width) / data.texel_size;  // An even line that is as wide as a ball
        const f32 share = outsideShare(place, radius, layout.size);
        if (!(share > 0.001F) || !std::isfinite(light.intensity.r + light.intensity.g + light.intensity.b)) {
            continue;
        }
        const CascadeOutsideData one{.center = light.center, .tall = light.half_height, .intensity = light.intensity * share, .place = place};
        // The strongest ones, when there are too many: the weakest of them is always the first
        if (count < MOST_OUTSIDE) {
            found[count++] = one;
            std::push_heap(found, found + count, weaker);
        } else if (weaker(one, found[0])) {
            std::pop_heap(found, found + count, weaker);
            found[count - 1] = one;
            std::push_heap(found, found + count, weaker);
        }
    }
    data.outside_count = count;
}

CascadeData makeData(const RadianceCascades::In& in, const Layout& layout) {
    const mat4f world = glm::transpose(in.view.view);  // The axes of the camera are its rows.
    CascadeData ret{};
    ret.eye = in.view.eye;
    ret.near = in.view.near;
    ret.right = vec3f{world[0]};
    ret.up = vec3f{world[1]};
    ret.forward = -vec3f{world[2]};
    ret.focal = in.view.focal;
    ret.extent = vec2i{in.view.size};
    ret.size = vec2i{layout.size};
    ret.air_size = vec2i{layout.airSize()};
    ret.shift = layout.shift;
    ret.texel = as<i32>(layout.texel);
    ret.texel_size = as<f32>(layout.texel) * in.distance / in.view.focal;
    ret.sun_dir = in.sun_dir;
    ret.sky = in.sky;
    ret.far_ground = in.far_ground;
    ret.levels = layout.levels;
    u32 probes = 0;
    for (u32 i = 0; i < layout.levels; ++i) {
        const Level& level = layout.level.at(i);
        ret.level[i] = {.first = level.first,
                        .size = vec2i{level.size},
                        .spacing = as<i32>(level.spacing),
                        .dirs = level.dirs,
                        .group = level.group,
                        .first_probe = probes,
                        .reach = level.reach,
                        .begin = level.begin,
                        .known = level.known,
                        .ramp_from = finite(level.ramp_from),
                        .ramp_to = finite(level.ramp_to),
                        .end = finite(level.end),
                        .near_until = level.near_until};
        probes += level.probes();
    }
    addOutside(ret, in, layout);
    return ret;
}

/// An image that a pass reads, and where its shader finds the number of it
struct Read {
    TexId CascadeData::* id;
    GraphImage image;
};
template <usize N, typename F>
void run(PassBuilder<PassKind::COMPUTE>& pass, const CascadeData& data, const std::array<Read, N>& reads, F&& record) {
    for (const Read& read : reads) {
        pass.sample(read.image);
    }
    pass.run([data, reads, record = std::forward<F>(record)](Pass& p) {
        CascadeData view = data;
        for (const Read& read : reads) {
            view.*read.id = p.tex(read.image);
        }
        p.view(view);
        record(p);
    });
}
}  // namespace

template <typename PC>
ComputePipeline<PC> RadianceCascades::add(const char* name, const char* shader, const ShaderConstants& constants) {
    return Pipelines::i().add<PC>(ComputeCI{.name = name, .shader = shader, .constants = constants});
}

void RadianceCascades::setQuality(GiQuality quality) {
    if (quality == GiQuality::OFF) {
        settings_.reset();
        return;
    }
    settings_ = Settings::of(quality);
    surfaces_ = add<CascadeSurfacesPC>("RC.Surfaces", "mle/shaders/cascade_surfaces.comp");
    edges_ = add<CascadeEdgesPC>("RC.Edges", "mle/shaders/cascade_edges.comp");
    air_ = add<CascadeAirPC>("RC.Air", "mle/shaders/cascade_air.comp");
    air_mips_ = add<CascadeAirPC>("RC.AirMips", "mle/shaders/cascade_air_mips.comp");
    probes_ = add<CascadeProbesPC>("RC.Probes", "mle/shaders/cascade_probes.comp");
    pixels_ = add<CascadePixelsPC>("RC.Pixels", "mle/shaders/cascade_pixels.comp");
    // One thread for each direction, and so many probes in a group that it is as large for every cascade
    const f64 threads = settings_->dirs << (settings_->levels - 1);
    cascade_ = add<CascadePC>("RC.Cascade", "mle/shaders/cascade.comp", {{"THREADS", threads}, {"FIRST", 0}});
    first_cascade_ = add<CascadePC>("RC.Cascade.First", "mle/shaders/cascade.comp", {{"THREADS", threads}, {"FIRST", 1}});
}

std::optional<RadianceCascades::Out> RadianceCascades::draw(Graph& g, const In& in) const {
    const vec2u visible{in.view.visible};
    if (!settings_ || std::min(visible.x, visible.y) < MIN_SIDE) {
        return {};
    }
    const auto layout_r = Layout::make(*settings_, {.visible = visible, .guard = as<u32>(in.view.guard), .ground_moved = in.ground_moved});
    if (!layout_r) {
        return {};
    }
    const Layout& layout = *layout_r;
    const CascadeData data = makeData(in, layout);
    using enum Fmt;
    using D = CascadeData;

    Out out;
    out.layout = layout;
    out.solid = g.image("RC.Solid", {.format = RGBA16F, .extent = layout.size});
    out.source = g.image("RC.Source", {.format = R11G11B10F, .extent = layout.size});
    out.emission = g.image("RC.Emission", {.format = R11G11B10F, .extent = layout.size});
    out.normal = g.image("RC.Normal", {.format = A2B10G10R10, .extent = layout.size});
    out.air = g.image("RC.Air", {.format = R11G11B10F, .extent = layout.airSize(), .mips = AIR_MIPS});
    out.air_shape = g.image("RC.AirShape", {.format = RGBA16F, .extent = layout.airSize(), .mips = AIR_MIPS});

    auto surfaces = g.compute("RC.Surfaces");
    surfaces.write(out.solid).write(out.source).write(out.emission).write(out.normal);
    run(surfaces, data,
        std::array{Read{&D::depth, in.depth}, Read{&D::ground_depth, in.ground_depth}, Read{&D::camera_normal, in.normal},
                   Read{&D::camera_emission, in.emission}, Read{&D::camera_extra, in.extra}, Read{&D::camera_source, in.source}},
        [pipeline = surfaces_, out](Pass& p) {
            p.dispatch(pipeline, {.solid = p.img(out.solid), .source = p.img(out.source), .emission = p.img(out.emission), .normal = p.img(out.normal)},
                       p.groups(out.solid));
        });

    auto edges = g.compute("RC.Edges");
    edges.readWrite(out.solid);
    run(edges, data,
        std::array{Read{&D::depth, in.depth}, Read{&D::ground_depth, in.ground_depth}, Read{&D::camera_normal, in.normal}, Read{&D::normal, out.normal}},
        [pipeline = edges_, out](Pass& p) { p.dispatch(pipeline, {.solid = p.img(out.solid)}, p.groups(out.solid)); });

    auto air = g.compute("RC.Air");
    air.write(out.air.mip(0)).write(out.air_shape.mip(0));
    if (in.media) {
        air.sample(in.media->light).sample(in.media->shape);
    }
    run(air, data,
        std::array{Read{&D::depth, in.depth}, Read{&D::ground_depth, in.ground_depth}, Read{&D::camera_normal, in.normal},
                   Read{&D::camera_emission, in.emission}, Read{&D::camera_extra, in.extra}, Read{&D::solid, out.solid}},
        [pipeline = air_, out, media = in.media](Pass& p) {
            p.dispatch(pipeline,
                       {.from = media ? p.tex(media->light) : 0,
                        .from_shape = media ? p.tex(media->shape) : 0,
                        .air = p.img(out.air.mip(0)),
                        .shape = p.img(out.air_shape.mip(0))},
                       p.groups(out.air));
        });
    for (u32 i = 1; i < AIR_MIPS; ++i) {
        const auto from = out.air.mip(i - 1);
        const auto from_shape = out.air_shape.mip(i - 1);
        const auto to = out.air.mip(i);
        const auto to_shape = out.air_shape.mip(i);
        g.compute("RC.AirMips", i).sample(from).sample(from_shape).write(to).write(to_shape).run([=, pipeline = air_mips_](Pass& p) {
            p.dispatch(pipeline, {.from = p.tex(from), .from_shape = p.tex(from_shape), .air = p.img(to), .shape = p.img(to_shape)}, p.groups(to));
        });
    }

    const auto& last = data.level[layout.levels - 1];
    out.probes = g.buffer("RC.Probes", sizeof(CascadeProbeData) * (last.first_probe + as<u64>(last.size.x * last.size.y)));
    auto probes = g.compute("RC.Probes");
    probes.write(out.probes);
    run(probes, data, std::array{Read{&D::depth, in.depth}, Read{&D::ground_depth, in.ground_depth}, Read{&D::normal, out.normal}},
        [pipeline = probes_, out](Pass& p) {
            const vec2u most = (out.layout.level[0].size + 7U) / 8U;  // Each cascade has fewer than the one before.
            p.dispatch(pipeline, {.probes = p.addr(out.probes)}, vec3u{most, out.layout.levels});
        });

    for (GraphImage& color : out.colors) {
        color = g.image("RC.Colors", {.format = RGBA16F, .extent = layout.level[0].size});
    }
    for (u32 i = layout.levels; i-- > 0;) {
        auto pass = g.compute("RC.Cascade", i);
        pass.read(out.probes);
        if (i + 1 < layout.levels) {
            pass.read(out.rays.at(i + 1));
        }
        if (i > 0) {
            out.rays.at(i) = g.buffer("RC.Rays", as<u64>(layout.level.at(i).storedRays()) * RAY_BYTES);
            pass.write(out.rays.at(i));
        } else {
            pass.write(out.colors[0]).write(out.colors[1]).write(out.colors[2]);
        }
        run(pass, data,
            std::array{Read{&D::depth, in.depth}, Read{&D::ground_depth, in.ground_depth}, Read{&D::solid, out.solid}, Read{&D::source, out.source},
                       Read{&D::emission, out.emission}, Read{&D::normal, out.normal}, Read{&D::air, out.air}, Read{&D::air_shape, out.air_shape}},
            [pipeline = i > 0 ? cascade_ : first_cascade_, out, i](Pass& p) {
                const Level& level = out.layout.level.at(i);
                p.dispatch(pipeline,
                           {.probes = p.addr(out.probes),
                            .next = i + 1 < out.layout.levels ? p.addr(out.rays.at(i + 1)) : 0,
                            .rays = i > 0 ? p.addr(out.rays.at(i)) : 0,
                            .level = i,
                            .red = i > 0 ? 0 : p.img(out.colors[0]),
                            .green = i > 0 ? 0 : p.img(out.colors[1]),
                            .blue = i > 0 ? 0 : p.img(out.colors[2])},
                           vec3u{(level.probes() + level.group - 1) / level.group, 1, 1});
            });
    }

    out.light = g.image("RC.Light", {.format = RGBA16F, .extent = in.depth.extent()});
    auto pixels = g.compute("RC.Pixels");
    pixels.sample(out.colors[0]).sample(out.colors[1]).sample(out.colors[2]).read(out.probes).write(out.light);
    run(pixels, data, std::array{Read{&D::depth, in.depth}, Read{&D::camera_normal, in.normal}},
        [pipeline = pixels_, out, visible, guard = in.view.guard](Pass& p) {
            p.dispatch(pipeline,
                       {.probes = p.addr(out.probes),
                        .corner = vec2i{as<i32>(guard)},
                        .red = p.tex(out.colors[0]),
                        .green = p.tex(out.colors[1]),
                        .blue = p.tex(out.colors[2]),
                        .light = p.img(out.light)},
                       Pass::Groups{visible});
        });
    return out;
}
}  // namespace mle
