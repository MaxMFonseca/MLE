#include "CardInputs.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/packing.hpp>
#include <glm/gtx/component_wise.hpp>
#include <utility>

#include "mle/gpu/Gpu.h"
#include "mle/lighting/DirectLight.h"

namespace mle::light {
namespace {
constexpr f32 NEAR = 0.1F;

/// One number for each pixel, made by fn(pixel).
template <typename T, typename F>
ImageHnd picture(const char* name, Fmt format, vec2u size, const F& fn) {
    std::vector<T> pixels;
    pixels.reserve(as<usize>(size.x) * size.y);
    for (u32 y = 0; y < size.y; ++y) {
        for (u32 x = 0; x < size.x; ++x) {
            pixels.push_back(fn(vec2u{x, y}));
        }
    }
    return unwrap(Gpu::i().upload(ImageCI{.name = name, .format = format, .extent = size}, toBytes(pixels)));
}

/// A number without a sign, with 5 bits for the exponent and so many after it
f32 smallFloat(f32 v, i32 bits) {
    if (!(v > 0.0F)) {
        return 0.0F;
    }
    const f32 scale = std::ldexp(1.0F, bits - std::max(std::ilogb(v), -14));
    const f32 largest = 65536.0F - std::ldexp(1.0F, 15 - bits);
    return std::min(largest, std::nearbyint(v * scale) / scale);
}

/// Like R11G11B10F: half floats with fewer bits. What glm has for this is wrong for the smallest numbers.
u32 color(vec3f v) {
    const vec3f fits{smallFloat(v.r, 6), smallFloat(v.g, 6), smallFloat(v.b, 5)};
    return (glm::packHalf1x16(fits.r) >> 4U) | ((glm::packHalf1x16(fits.g) >> 4U) << 11U) | ((glm::packHalf1x16(fits.b) >> 5U) << 22U);
}

/// The average glowing air of each texel. A renderer draws it like this.
Picture<std::pair<vec4f, vec4f>> averageMedia(const Inputs& in, const cascades::Layout& layout) {
    const vec2f middle = 0.5F * vec2f{layout.size};
    const u32 pixels = layout.texel * layout.texel;
    Picture<std::pair<vec4f, vec4f>> ret{layout.size};
    for (u32 y = 0; y < layout.size.y; ++y) {
        for (u32 x = 0; x < layout.size.x; ++x) {
            auto& [light, shape] = ret[{x, y}];
            for (u32 i = 0; i < pixels; ++i) {
                const vec2u pixel = layout.pixelOf({x, y}, {i % layout.texel, i / layout.texel}, in.view.extent());
                const Media& media = in.media[pixel];
                const vec3f part = media.emission / as<f32>(pixels);
                const vec2f at = (layout.toTexels(vec2f{pixel} + 0.5F) - middle) / cascades::AIR_TEXELS;
                light += vec4f{part, 0.0F};
                shape += glm::compAdd(part) * vec4f{media.height / cascades::AIR_UNITS, media.half / cascades::AIR_UNITS, at};
            }
        }
    }
    return ret;
}
}  // namespace

vec2f packedNormal(vec3f normal) {
    const vec3f n = normal / (std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z));
    const vec2f sign{n.x >= 0.0F ? 1.0F : -1.0F, n.y >= 0.0F ? 1.0F : -1.0F};
    const vec2f place = n.z >= 0.0F ? vec2f{n} : (1.0F - glm::abs(vec2f{n.y, n.x})) * sign;
    return (glm::round(place * 511.0F) + 511.0F) / 1023.0F;
}

CardInputs::CardInputs(const Inputs& in, const Scene& scene) :
    distance_(in.view.camera().distance),
    ground_moved_(in.view.groundMoved()),
    sun_dir_(in.sun_dir),
    sky_(in.sky),
    far_ground_(in.far_ground) {
    const View& view = in.view;
    auto camera = mle::Camera::lookAt(view.eye(), view.camera().target);
    camera.fov = view.camera().fov_y;
    camera.near = NEAR;
    view_ = viewData(camera, {.visible = view.visible(), .guard = view.guard()});
    for (const Glow& glow : scene.glows) {
        lights_.push_back({.center = glow.center, .half_width = glow.half.x, .half_height = glow.half.z, .intensity = glow.intensity});
    }

    const vec2u size = view.extent();
    depth_ = picture<f32>("Kit.Depth", GBuffer::DEPTH, size, [&](vec2u px) { return NEAR / in.depth[px]; });
    ground_depth_ = picture<f32>("Kit.Ground", GBuffer::DEPTH, size, [&](vec2u px) { return NEAR / in.ground[px]; });
    normal_ = picture<u32>("Kit.Normal", GBuffer::NORMAL, size, [&](vec2u px) {
        return glm::packUnorm3x10_1x2(vec4f{packedNormal(in.normal[px]), 1.0F, as<f32>(std::to_underlying(in.occluder[px])) / 3.0F});
    });
    emission_ = picture<u32>("Kit.Emission", GBuffer::EMISSION, size, [&](vec2u px) { return color(in.emission[px]); });
    extra_ = picture<u64>("Kit.Extra", GBuffer::EXTRA, size, [&](vec2u px) { return glm::packHalf4x16({0.0F, 1.0F, in.moves[px] != 0 ? 1.0F : 0.0F, 0.0F}); });
    source_ = picture<u32>("Kit.Source", DirectLight::SOURCE, size, [&](vec2u px) { return color(in.source[px]); });

    const auto layout = unwrap(cascades::Layout::make({}, {.visible = view.visible(), .guard = view.guard(), .ground_moved = ground_moved_}));
    const auto media = averageMedia(in, layout);
    media_ = picture<u64>("Kit.Media", Fmt::RGBA16F, layout.size, [&](vec2u px) { return glm::packHalf4x16(media[px].first); });
    media_shape_ = picture<u64>("Kit.MediaShape", Fmt::RGBA16F, layout.size, [&](vec2u px) { return glm::packHalf4x16(media[px].second); });
}

RadianceCascades::In CardInputs::import(Graph& g) const {
    return {.view = view_,
            .distance = distance_,
            .ground_moved = ground_moved_,
            .sun_dir = sun_dir_,
            .sky = sky_,
            .far_ground = far_ground_,
            .lights = lights_,
            .depth = g.import(*depth_),
            .ground_depth = g.import(*ground_depth_),
            .normal = g.import(*normal_),
            .emission = g.import(*emission_),
            .extra = g.import(*extra_),
            .source = g.import(*source_),
            .media = {{.light = g.import(*media_), .shape = g.import(*media_shape_)}}};
}
}  // namespace mle::light
