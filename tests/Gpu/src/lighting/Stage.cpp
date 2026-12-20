#include "Stage.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <glm/gtc/packing.hpp>
#include <numbers>

#include "mle/utils/RNG.h"

void Stage::add(vec3f center, vec3f size, const Look& look, const quat& turn, u32 ball) {
    shapes_.push_back({
        .axes = glm::mat3_cast(turn),
        .center = center,
        .size = size,
        .ball = ball,
        .occluder = look.occluder,
        .albedo = look.albedo,
        .occlusion = look.occlusion,
        .emission = look.emission,
        .glow = look.glow,
        .roughness = look.roughness,
        .metal = look.metal,
    });
}

void Stage::ground(const Look& look, f32 slope) {
    const quat turn = glm::angleAxis(slope, vec3f{1.0F, 0.0F, 0.0F});
    box(turn * vec3f{0.0F, 0.0F, -1.0F}, {200.0F, 200.0F, 1.0F}, look, turn);
}

Stage Stage::random(u64 seed) {
    RNG rng{seed};
    const auto look = [&] {
        Look ret;
        ret.albedo = {rng.rngf(), rng.rngf(), rng.rngf()};
        ret.occlusion = rng.rngf();
        ret.emission = vec3f{rng.rngf(), rng.rngf(), rng.rngf()} * std::exp2(rng.rngf(-8.0F, 4.0F));
        ret.glow = rng.rngf();
        ret.roughness = rng.rngf();
        ret.metal = rng.rngf();
        ret.occluder = as<u32>(rng.rngf(0.0F, 3.999F));
        return ret;
    };
    Stage ret;
    ret.ground(look());
    for (u32 i = 0; i < 30; ++i) {
        const vec3f pos{rng.rngf(-18.0F, 18.0F), rng.rngf(-10.0F, 10.0F), rng.rngf(0.0F, 2.0F)};
        const vec3f size{rng.rngf(0.3F, 1.5F), rng.rngf(0.3F, 1.5F), rng.rngf(0.3F, 1.5F)};
        ret.add(pos, size, look(), glm::angleAxis(rng.rngf(0.0F, 3.0F), glm::normalize(vec3f{rng.rngf(-1.0F, 1.0F), rng.rngf(-1.0F, 1.0F), 0.5F})), i % 2);
    }
    return ret;
}

void Stage::draw(Pass& p, const GraphicsPipeline<ShapesPC>& pipeline, const ViewData& view, u32 number) const {
    const auto memory = Gpu::i().frame().alloc<Shape>(std::max<usize>(shapes_.size(), 1));
    std::ranges::copy(shapes_, memory.cpu);
    p.view(view);
    p.bind(pipeline, {.shapes = memory.gpu, .count = as<u32>(shapes_.size()), .number = number});
    p.draw(3);
}

GBuffer Stage::draw(Graph& g, const ViewData& view) const {
    const GBuffer ret{g, view};
    auto pass = g.graphics("Shapes");
    ret.draw(pass, Clear{});
    pass.run([=, this](Pass& p) { draw(p, surface_, view); });
    return ret;
}

SunShadow Stage::cast(Graph& g, const ViewData& view, const SunShadow::CI& ci) const {
    const SunShadow ret{g, view, ci};
    ViewData sun{};
    sun.view_proj = ret.view_proj;
    sun.view_proj_inv = glm::inverse(ret.view_proj);
    sun.size = vec2f{ret.map.extent()};
    g.graphics("Shapes.Shadow").depth(ret.map, Clear{}).run([=, this](Pass& p) { draw(p, shadow_, sun); });
    return ret;
}

void Stage::cast(Graph& g, const ViewData& view, std::span<const Lamp> lamps, LampShadows& shadows, u64 things) const {
    shadows.begin(g, lamps, view);
    for (const auto& side : shadows.sides()) {
        if (shadows.change(side, things)) {
            ViewData lamp{};
            lamp.view_proj = side.view_proj;
            lamp.view_proj_inv = glm::inverse(side.view_proj);
            lamp.size = vec2f{side.map.extent()};
            g.graphics("Shapes.LampShadow", side.layer).depth(side.map, Clear{}).run([=, this](Pass& p) { draw(p, shadow_, lamp); });
        }
    }
}

Stage::Hit Stage::trace(const Ray3f& ray) const {
    Hit ret;
    for (const auto& shape : shapes_) {
        const glm::dmat3 axes{shape.axes};
        const vec3d from = glm::transpose(axes) * vec3d{ray.origin() - shape.center};
        const vec3d dir = glm::transpose(axes) * vec3d{ray.direction()};
        const vec3d size{shape.size};
        const auto hit = [&](f64 t, vec3d normal) {
            if (t > 0.0 && t < ret.distance) {
                ret = {.shape = &shape, .distance = t, .pos = ray.at(as<f32>(t)), .normal = vec3f{glm::normalize(axes * normal)}};
            }
        };
        if (shape.ball != 0) {
            const vec3d p = from / size;
            const vec3d d = dir / size;
            const f64 b = glm::dot(p, d);
            if (const f64 left = (b * b) - (glm::dot(d, d) * (glm::dot(p, p) - 1.0)); left >= 0.0) {
                const f64 t = (-b - std::sqrt(left)) / glm::dot(d, d);
                hit(t, (p + (d * t)) / size);
            }
            continue;
        }
        for (i32 axis = 0; axis < 3; ++axis) {
            const f64 side = dir[axis] > 0.0 ? -1.0 : 1.0;
            const f64 t = (side * size[axis] - from[axis]) / dir[axis];
            const vec3d at = glm::abs(from + (dir * t));
            const i32 a = (axis + 1) % 3;
            const i32 b = (axis + 2) % 3;
            if (at[a] <= size[a] && at[b] <= size[b]) {
                vec3d normal{0.0};
                normal[axis] = side;
                hit(t, normal);
            }
        }
    }
    return ret;
}

Camera gameCamera(vec3f target, f32 pitch, f32 distance) {
    auto ret = Camera::lookAt(target + (distance * vec3f{0.0F, -std::cos(pitch), std::sin(pitch)}), target);
    ret.fov = glm::radians(42.0F);
    return ret;
}

vec2u Photo::pixelOf(const Shot& shot, vec3f pos) const {
    const auto pixel = shot.camera.project(pos, vec2f{shot.view.visible});
    EXPECT_TRUE(pixel.has_value());
    const vec2f ret = pixel.value_or(vec2f{0.0F}) + as<f32>(shot.view.guard);
    EXPECT_TRUE(ret.x >= 0.0F && ret.y >= 0.0F && ret.x < as<f32>(size.x) && ret.y < as<f32>(size.y)) << fmt::format("{} is not in the picture", pos);
    return vec2u{glm::clamp(ret, vec2f{0.0F}, vec2f{size} - 1.0F)};
}

Lit drawLit(Graph& g, DirectLight& direct, const Stage& stage, const Shot& shot) {
    const auto view = viewData(shot.camera, shot.view);
    const auto gbuffer = stage.draw(g, view);
    std::optional<SunShadow> shadow;
    if (shot.shadow) {
        shadow = stage.cast(g, view, {.sun_dir = shot.day.sun_dir, .heights = shot.heights});
    }
    if (shot.lamp_shadows != nullptr) {
        stage.cast(g, view, shot.lamps, *shot.lamp_shadows, shot.lamp_things);
    }
    const auto light = direct.draw(g, {.gbuffer = gbuffer,
                                       .view = view,
                                       .day = shot.day,
                                       .lamps = shot.lamps,
                                       .shadow = shadow,
                                       .lamp_shadows = shot.lamp_shadows,
                                       .source = true,
                                       .ambient = shot.ambient});
    return {.view = view, .gbuffer = gbuffer, .light = light};
}

Photo photograph(const Stage& stage, const Shot& shot) {
    GraphCache cache;
    DirectLight direct;
    Pixels lit;
    Pixels source;
    Photo ret;
    const auto point = runGraph(cache, [&](Graph& g) {
        const auto light = drawLit(g, direct, stage, shot).light;
        lit = {g, light.lit};
        source = {g, light.source.value_or(GraphImage{})};
        ret.size = light.lit.extent();
    });
    ret.lit = lit.read(point);
    for (const auto& pixel : source.read(point)) {
        ret.source.emplace_back(pixel);
    }
    return ret;
}

std::vector<LightProbeResult> probeLight(const Stage& stage, const Shot& shot, const std::vector<LightProbe>& probes) {
    const auto pipeline = Pipelines::i().add<LightProbePC>(ComputeCI{.name = "LightProbe", .shader = "shaders/light_probe.comp"});
    const auto results = unwrap(Gpu::i().create(BufferCI{.name = "Results", .size = probes.size() * sizeof(LightProbeResult)}));
    GraphCache cache;
    DirectLight direct;
    runGraph(cache, [&](Graph& g) {
        const auto lights = drawLit(g, direct, stage, shot).light.lights;
        const auto to = g.import(*results);
        auto pass = g.compute("LightProbe");
        lights.sample(pass);
        pass.write(to).run([=, &probes](Pass& p) {
            const auto from = Gpu::i().frame().alloc<LightProbe>(probes.size());
            std::ranges::copy(probes, from.cpu);
            p.view(lights.view(p));
            p.bind(pipeline, {.probes = from.gpu, .results = p.addr(to), .count = as<u32>(probes.size()), .pad = 0});
            p.dispatchPixels({probes.size(), 1});
        });
    });
    return readValues<LightProbeResult>(*results);
}

vec3f unpackLight(u32 packed) {
    // They are half floats with fewer bits.
    return {glm::unpackHalf1x16(as<u16>((packed & 0x7FFU) << 4U)), glm::unpackHalf1x16(as<u16>(((packed >> 11U) & 0x7FFU) << 4U)),
            glm::unpackHalf1x16(as<u16>((packed >> 22U) << 5U))};
}

Pixels::Pixels(Graph& g, const GraphImage& image) :
    format_(image.format()),
    buffer_(unwrap(Gpu::i().create(BufferCI{.name = "Pixels", .size = imageBytes(image.format(), image.extent()), .readback = true}))) {
    g.copy(image, g.import(*buffer_));
}

std::vector<vec4f> Pixels::read(const GpuPoint& point) const {
    check(Gpu::i().wait(point, FOREVER));
    const usize step = fmtInfo(format_).block_bytes;
    std::vector<vec4f> ret(buffer_->size() / step);
    for (usize i = 0; i < ret.size(); ++i) {
        const u8* from = buffer_->data() + (i * step);
        const auto number = [&]<typename T>(T value) {
            std::memcpy(&value, from, sizeof(T));
            return value;
        };
        switch (format_) {
            case Fmt::RGBA16F:
                ret[i] = glm::unpackHalf4x16(number(u64{}));
                break;
            case Fmt::R11G11B10F:
                ret[i] = vec4f{unpackLight(number(u32{})), 1.0F};
                break;
            case Fmt::A2B10G10R10:
                ret[i] = glm::unpackUnorm3x10_1x2(number(u32{}));
                break;
            case Fmt::RGBA8:
            case Fmt::RGBA8_SRGB:
                ret[i] = glm::unpackUnorm4x8(number(u32{}));
                break;
            case Fmt::RG8:
                ret[i] = vec4f{glm::unpackUnorm2x8(number(u16{})), 0.0F, 1.0F};
                break;
            case Fmt::D32F:
                ret[i] = vec4f{number(f32{}), 0.0F, 0.0F, 1.0F};
                break;
            default:
                ADD_FAILURE() << "nobody has needed " << fmt::format("{}", format_) << " so far";
                return ret;
        }
    }
    return ret;
}

vec3f referenceAround(const Look& look, vec3f normal, vec3f to_eye, const Daylight& day) {
    const auto from = [&](vec3f way) {
        return glm::mix(lightColor(day.ground_color, day.ground_power), lightColor(day.sky_color, day.sky_power), 0.5F + (0.5F * glm::normalize(way).z));
    };
    const f32 roughness = std::max(look.roughness, 0.1F);
    const f32 cosine = std::max(glm::dot(normal, to_eye), 0.05F);
    const vec3f straight = glm::mix(vec3f{0.04F}, look.albedo, look.metal);
    const f32 flat = std::lerp(0.05F, 1.0F, std::pow(1.0F - (roughness * roughness), 2.0F)) * std::pow(1.0F - cosine, 5.0F);
    const vec3f color = glm::mix(look.albedo, straight + ((1.0F - straight) * flat), look.metal);
    return look.occlusion * color * glm::mix(from(normal), from(glm::mix(glm::reflect(-to_eye, normal), normal, look.roughness)), look.metal);
}
Look lookOf(const Shape& shape) {
    return {
        .albedo = shape.albedo,
        .occlusion = shape.occlusion,
        .emission = shape.emission,
        .glow = shape.glow,
        .roughness = shape.roughness,
        .metal = shape.metal,
        .occluder = shape.occluder,
    };
}

vec3f referenceBrdf(const Look& look, vec3f normal, vec3f to_light, vec3f to_eye) {
    // The formulas as they are in the papers
    const vec3d n{normal};
    const vec3d l{to_light};
    const vec3d v{to_eye};
    const f64 n_l = glm::dot(n, l);
    if (n_l <= 0.0) {
        return vec3f{0.0F};
    }
    const f64 n_v = std::max(glm::dot(n, v), 0.05);
    const vec3d h = glm::normalize(l + v);
    const f64 alpha = std::pow(std::max(look.roughness, 0.1F), 2.0);
    const f64 cos2 = std::pow(glm::dot(n, h), 2.0);
    const f64 tan2 = (1.0 - cos2) / cos2;
    const f64 d = 1.0 / (std::numbers::pi * alpha * alpha * cos2 * cos2 * std::pow(1.0 + (tan2 / (alpha * alpha)), 2.0));
    const auto lambda = [&](f64 cosine) { return (std::sqrt(1.0 + (alpha * alpha * (1.0 - (cosine * cosine)) / (cosine * cosine))) - 1.0) / 2.0; };
    const f64 g = 1.0 / (1.0 + lambda(n_l) + lambda(n_v));
    const vec3d albedo{look.albedo};
    const vec3d straight = glm::mix(vec3d{0.04}, albedo, as<f64>(look.metal));
    const auto fresnel = [&](f64 cosine, f64 most) { return straight + ((1.0 - straight) * most * std::pow(1.0 - cosine, 5.0)); };
    const vec3d specular = fresnel(glm::dot(v, h), 1.0) * (d * g / (4.0 * n_l * n_v));
    const vec3d reflected = fresnel(n_v, 0.05 + (0.95 * std::pow(1.0 - alpha, 2.0)));
    const vec3d diffuse = albedo * (1.0 - look.metal) * (1.0 - reflected) / std::numbers::pi;
    // A white card has pi times less light than gets to it, so light with the power 1 is pi.
    return vec3f{(diffuse + specular) * (n_l * std::numbers::pi)};
}

vec3f referenceLight(const Look& look, vec3f pos, vec3f normal, vec3f to_eye, const Shot& shot, f32 sun_seen) {
    vec3f ret = referenceBrdf(look, normal, glm::normalize(shot.day.sun_dir), to_eye) * lightColor(shot.day.sun_color, shot.day.sun_power) * sun_seen;
    for (const auto& lamp : shot.lamps) {
        const f32 distance = glm::distance(lamp.pos, pos);
        if (distance < lamp.reach) {
            const f32 left = std::pow(1.0F - std::pow(distance / lamp.reach, 4.0F), 2.0F) / std::pow(std::max(distance, lamp.size), 2.0F);
            ret += referenceBrdf(look, normal, (lamp.pos - pos) / distance, to_eye) * lightColor(lamp.color, lamp.power) * left;
        }
    }
    return ret;
}
