#include "Inputs.h"

#include <algorithm>
#include <cmath>

#include "Parallel.h"
#include "mle/core/Assert.h"

namespace mle::light {
namespace {
void renderSurfaces(Inputs& in, const Scene& scene) {
    const vec3f eye = in.view.eye();
    parallelFor(in.view.extent().y, 4, [&](usize begin, usize end) {
        for (u32 y = as<u32>(begin); y < end; ++y) {
            for (u32 x = 0; x < in.view.extent().x; ++x) {
                const vec2u pixel{x, y};
                const vec3f ray = in.view.ray(vec2f{pixel} + 0.5F);
                const f32 length = glm::length(ray);
                const vec3f dir = ray / length;

                const Hit hit = scene.see(eye, dir);
                const vec3f pos = eye + (dir * hit.t);
                const vec3f normal = scene.normal(hit, pos);
                const Material material = scene.material(hit, pos);
                in.depth[pixel] = hit.t / length;
                in.ground[pixel] = hit.object == nullptr ? in.depth[pixel] : scene.ground.intersect(eye, dir, inf<f32>()) / length;
                in.normal[pixel] = normal;
                in.albedo[pixel] = material.albedo;
                in.occluder[pixel] = material.occluder;
                in.moves[pixel] = material.moves ? 1 : 0;
                if (material.occluder != Occluder::NONE) {
                    in.source[pixel] = scene.source(pos, normal, material);
                    in.emission[pixel] = material.emission * material.gi_scale;
                }
            }
        }
    });
}

/// Adds up what each glow leaves in the pixels it covers, like additive blending does. A pixel is the average of many rays, so
/// small glows keep their power wherever they are.
void renderMedia(Inputs& in, const Scene& scene) {
    constexpr u32 RAYS = 4;  // Along one side of a pixel
    const View& view = in.view;
    for (const auto& glow : scene.glows) {
        vec2f min{inf<f32>()};
        vec2f max{-inf<f32>()};
        for (const vec3f corner : AABB{glow.center - glow.half, glow.center + glow.half}.corners()) {
            const vec2f px{view.project(corner)};
            min = glm::min(min, px);
            max = glm::max(max, px);
        }
        const vec2i first = glm::max(vec2i{glm::floor(min)}, vec2i{0});
        const vec2i last = glm::min(vec2i{glm::floor(max)}, vec2i{view.extent()} - 1);
        const vec3f density = glow.density();
        for (i32 y = first.y; y <= last.y; ++y) {
            for (i32 x = first.x; x <= last.x; ++x) {
                const vec2u pixel{x, y};
                Media sum;
                for (u32 i = 0; i < RAYS * RAYS; ++i) {
                    const vec3f ray = view.ray(vec2f{pixel} + ((vec2f{i % RAYS, i / RAYS} + 0.5F) / as<f32>(RAYS)));
                    const f32 length = glm::length(ray);
                    auto part = glow.intersect(view.eye(), ray / length);
                    if (!part || part->near >= in.ground[pixel] * length) {
                        continue;
                    }
                    part->far = std::min(part->far, in.ground[pixel] * length);
                    const f32 inside = part->far - part->near;
                    const f32 down = ray.z / length;
                    sum.emission += density * (inside / (RAYS * RAYS));
                    sum.height += inside * (view.eye().z + (0.5F * (part->near + part->far) * down));
                    sum.half += inside * (0.5F * inside * -down);
                }
                if (sum.emission == vec3f{0.0F}) {
                    continue;
                }
                // The heights are sums over `inside` so far. All rays of one glow have the same color, so that is the brightness, too.
                const f32 to_weight = (density.r + density.g + density.b) / (RAYS * RAYS);
                Media& media = in.media[pixel];
                media.emission += sum.emission;
                media.height += sum.height * to_weight;
                media.half += sum.half * to_weight;
            }
        }
    }
    for (u32 y = 0; y < view.extent().y; ++y) {
        for (u32 x = 0; x < view.extent().x; ++x) {
            Media& media = in.media[{x, y}];
            if (const f32 weight = media.emission.r + media.emission.g + media.emission.b; weight > 0.0F) {
                media.height /= weight;
                media.half /= weight;
            }
        }
    }
}
}  // namespace

Inputs renderInputs(const Scene& scene, const View& view) {
    MLE_CHECK(view.ray({0.0F, 0.0F}).z < 0.0F, "the camera sees the horizon, pitch {}", view.camera().pitch);
    const vec2u size = view.extent();
    Inputs ret{
        .view = view,
        .ground = Picture<f32>{size},
        .depth = Picture<f32>{size},
        .normal = Picture<vec3f>{size},
        .albedo = Picture<vec3f>{size},
        .occluder = Picture<Occluder>{size},
        .moves = Picture<u8>{size},
        .source = Picture<vec3f>{size},
        .emission = Picture<vec3f>{size},
        .media = Picture<Media>{size},
        .sun_dir = scene.sun_dir,
        .sky = scene.sky,
        .far_ground = scene.farGround(),
    };
    renderSurfaces(ret, scene);
    renderMedia(ret, scene);
    return ret;
}
}  // namespace mle::light
