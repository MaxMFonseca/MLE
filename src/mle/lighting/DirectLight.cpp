#include "DirectLight.h"

#include <algorithm>

#include "mle/gpu/Gpu.h"

namespace mle {
namespace {
/// Into memory of this frame
template <typename T>
GpuPtr<T> upload(std::span<const T> values) {
    if (values.empty()) {
        return {0};
    }
    const auto memory = Gpu::i().frame().alloc<T>(values.size());
    std::ranges::copy(values, memory.cpu);
    return memory.gpu;
}

/// The light of a day. A number that makes no sense counts as none, or it would make everything black.
vec3f safeLight(const Color& color, f32 power) {
    constexpr f32 MOST = 1e12F;                                              // Shaders cannot calculate with numbers that have no end.
    return glm::min(glm::max(vec3f{0.0F}, lightColor(color, power)), MOST);  // In this order, because it can be no number.
}
}  // namespace

ViewData Lights::view(const Pass& p) const {
    ViewData ret = view_;
    if (shadow_map_) {
        ret.light.shadow_map = p.tex(*shadow_map_);
    }
    return ret;
}

DirectLight::Out DirectLight::draw(Graph& g, const In& in) {
    tiles_.build(in.lamps, in.view);
    const vec3f sun = safeLight(in.day.sun_color, in.day.sun_power);
    const bool has_shadow = in.shadow && sun != vec3f{0.0F};  // Without it, nobody needs to draw the map.
    const auto shadow = has_shadow ? *in.shadow : SunShadow{};
    Out out;
    out.lights.view_ = in.view;
    out.lights.view_.light = {
        .sun_dir = SunShadow::direction(in.day.sun_dir),
        .shadow_map = 0,
        .sun = sun,
        .shadow_offset = SHADOW_RADIUS * shadow.pixel,
        .sky = safeLight(in.day.sky_color, in.day.sky_power),
        .lamp_words = as<u32>(tiles_.lamps().size() + 31) / 32,
        .ground = safeLight(in.day.ground_color, in.day.ground_power),
        .pad = 0,
        .shadow = shadow.view_proj,
        .lamps = upload(tiles_.lamps()),
        .tiles = upload(tiles_.tiles()),
    };
    if (has_shadow) {
        out.lights.shadow_map_ = shadow.map;
    }

    out.lit = g.image("Lit", {.format = LIT, .extent = in.gbuffer.depth.extent()});
    auto pass = g.compute("DirectLight");
    in.gbuffer.sample(pass);
    out.lights.sample(pass);
    pass.write(out.lit);
    if (in.source) {
        out.source = g.image("LightSource", {.format = SOURCE, .extent = out.lit.extent()});
        pass.write(*out.source);
    }
    pass.run([pipeline = pipeline_, gbuffer = in.gbuffer, out](Pass& p) {
        ViewData view = out.lights.view(p);
        view.gbuffer = gbuffer.ids(p);
        p.view(view);
        p.dispatch(pipeline, {.lit = p.img(out.lit), .source = out.source ? p.img(*out.source) : 0}, p.groups(out.lit));
    });
    return out;
}
}  // namespace mle
