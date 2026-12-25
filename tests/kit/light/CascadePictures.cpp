#include "CascadePictures.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/common.hpp>
#include <utility>

#include "CascadeSlice.h"
#include "Parallel.h"

namespace mle::light {
using namespace cascades;

namespace {
template <typename F>
void forTexels(vec2u size, const F& fn) {
    parallelFor(size.y, 4, [&](usize begin, usize end) {
        for (u32 y = as<u32>(begin); y < end; ++y) {
            for (u32 x = 0; x < size.x; ++x) {
                fn(vec2u{x, y});
            }
        }
    });
}

/// Things that float and glow, like projectiles, don't block anything. They are glowing air.
bool isAir(const Inputs& in, vec2u pixel) {
    return in.occluder[pixel] == Occluder::NORMAL && in.emission[pixel] != vec3f{0.0F};
}
}  // namespace

void CascadePictures::Air::add(f32 weight, const Air& more) {
    light += weight * more.light;
    height += weight * more.height;
    half += weight * more.half;
    at += weight * more.at;
}

void CascadePictures::Air::pack() {
    const f32 exact = brightness(light);
    light = packedColor(light * std::min(1.0F, AIR_BRIGHTEST / std::max(exact, 1e-6F)));
    const f32 change = exact > 0.0F ? brightness(light) / exact : 0.0F;
    for (f32* v : {&height, &half, &at.x, &at.y}) {
        *v = halfFloat(*v * change);
    }
}

CascadePictures::CascadePictures(const Inputs& in, const Scene& scene, const Layout& layout) :
    in_(in),
    layout_(layout),
    texel_size_(as<f32>(layout.texel) / in.view.pixelsPerUnit()),
    solid_(layout.size),
    surface_(layout.size),
    air_(1, Picture<Air>{layout.airSize()}) {
    const vec2u middle = in.view.extent() / 2U;
    floor_inv_ = 1.0F / (in.view.ray(vec2f{middle} + 0.5F).z * in.ground[middle]);
    // Each of these is one pass, because it reads other texels of the one before
    forTexels(layout.size, [&](vec2u texel) { makeSurface(texel); });
    forTexels(layout.size, [&](vec2u texel) { makeFarEdge(texel); });
    forTexels(layout.size, [&](vec2u texel) { makeAir(texel); });
    while (air_.size() < AIR_MIPS) {
        halve();
    }
    findOutside(scene);
}

f32 CascadePictures::invDepth(vec2u texel, vec2f at, f32 ray_z) const {
    const Solid& solid = solid_[texel];
    return solid.inv_depth + glm::dot(solid.slope, at - vec2f{texel} - 0.5F) + (floor_inv_ * ray_z);
}

vec3f CascadePictures::flatNormal(const Picture<f32>& depth, vec2u pixel) const {
    const vec2i last = vec2i{depth.size()} - 1;
    const auto near = [&](vec2i step) { return vec2u{glm::clamp(vec2i{pixel} + step, vec2i{0}, last)}; };
    const auto from = [&](vec2u px) { return in_.view.ray(vec2f{px} + 0.5F) * depth[px]; };
    const f32 here = 1.0F / depth[pixel];
    // 1 / depth is linear on a flat surface, so the side where that is true belongs to it
    const auto bend = [&](vec2i step) { return std::abs(here + (1.0F / depth[near(2 * step)]) - (2.0F / depth[near(step)])); };
    const auto along = [&](vec2i step) {
        const vec2u back = near(-step);
        const vec2u on = near(step);
        const bool use_back = on == pixel || (back != pixel && bend(-step) < bend(step));
        return use_back ? from(pixel) - from(back) : from(on) - from(pixel);
    };
    return glm::normalize(glm::cross(along({0, 1}), along({1, 0})));
}

void CascadePictures::makeSurface(vec2u texel) {
    const View& view = in_.view;
    const vec2u pixel = pixelOf(texel);
    const Occluder kind = in_.occluder[pixel];
    const bool air = isAir(in_, pixel);
    const bool none = kind == Occluder::NONE || air;
    const bool ground = none || in_.depth[pixel] == in_.ground[pixel];

    // The plane of the surface, with dot(plane, ray) = 1 / depth. Seen from the side it would be endlessly steep
    const Picture<f32>& depth = ground ? in_.ground : in_.depth;
    const vec3f normal = flatNormal(depth, pixel);
    const vec3f through = view.ray(vec2f{pixel} + 0.5F);
    const vec3f to_it = glm::normalize(through);
    const f32 cos = glm::dot(normal, to_it);
    const vec3f bent = normal + (to_it * (std::min(cos, -STEEPEST) - cos));
    const vec3f plane = (bent / (glm::dot(bent, through) * depth[pixel])) - vec3f{0.0F, 0.0F, floor_inv_};

    const auto wide = as<f32>(layout_.texel);
    solid_[texel] = {.inv_depth = halfFloat(glm::dot(plane, ray(vec2f{texel} + 0.5F))),
                     .slope = {halfFloat(glm::dot(plane, view.stepX()) * wide), halfFloat(glm::dot(plane, view.stepY()) * wide)},
                     .thick = ground ? inf<f32>() : halfFloat(thickness(kind))};
    surface_[texel] = {.source = none ? vec3f{0.0F} : packedColor(in_.source[pixel]),
                       .emission = none ? vec3f{0.0F} : packedColor(in_.emission[pixel]),
                       .normal = normal,
                       .ground = ground};
}

/// The camera sees the top of things that go down to the ground. Where that ends is their far side, and what is below that is open.
void CascadePictures::makeFarEdge(vec2u texel) {
    const vec2u pixel = pixelOf(texel);
    if (surface_[texel].ground || in_.occluder[pixel] != Occluder::SOLID) {
        return;
    }
    const vec3f start = in_.position(pixel);
    const vec3f through = ray(vec2f{texel} + 0.5F);
    const f32 length = glm::length(vec2f{through});
    const vec2f away = vec2f{through} / length;
    vec2f step = in_.view.projectDirection(start, {away, 0.0F});
    step /= std::max(std::abs(step.x), std::abs(step.y));

    // How far away the same height is there. When the camera looks flat, one texel can be more of a flat top than the largest gap
    const auto flat = [&](vec2f at) {
        const vec3f there = ray(at);
        return glm::dot(vec2f{there * ((start.z - in_.view.eye().z) / there.z)} - vec2f{start - in_.view.eye()}, away);
    };
    f32 far = 0.0F;
    bool found = false;
    for (u32 k = 1; k <= MOST_AWAY && !found; ++k) {
        const vec2f at = vec2f{texel} + 0.5F + (step * as<f32>(k));
        if (!contains(at)) {
            break;
        }
        const vec2u other = pixelOf(vec2u{at});
        const f32 distance = glm::dot(vec2f{in_.position(other)} - vec2f{start}, away);
        const f32 one_step = flat(at) - flat(at - step);
        found = surface_[vec2u{at}].ground || in_.occluder[other] != Occluder::SOLID || distance > far + one_step + EDGE_GAP;
        far = found ? far : std::max(far, distance);
    }
    const f32 thick = std::max(0.02F, far + (0.5F * texel_size_)) * -through.z / length;
    const f32 floor = in_.view.eye().z + (through.z * in_.ground[pixel]);
    solid_[texel].thick = !found || start.z - thick <= floor ? inf<f32>() : halfFloat(thick);
}

void CascadePictures::makeAir(vec2u texel) {
    const vec2f middle = 0.5F * vec2f{layout_.size};
    const vec2f place = vec2f{texel} + 0.5F;
    const vec2f to_border = glm::min(place, vec2f{layout_.size} - place);
    const u32 pixels = layout_.texel * layout_.texel;
    const f32 share = insideShare(to_border.x) * insideShare(to_border.y) / as<f32>(pixels);
    const auto air_of = [&](vec3f light, f32 height, f32 half, vec2f at) {
        const f32 weight = brightness(light);
        return Air{.light = light, .height = weight * height / AIR_UNITS, .half = weight * half / AIR_UNITS, .at = weight * (at - middle) / AIR_TEXELS};
    };

    Air air;
    for (u32 i = 0; i < pixels; ++i) {
        const vec2u pixel = layout_.pixelOf(texel, {i % layout_.texel, i / layout_.texel}, in_.view.extent());
        const Media& media = in_.media[pixel];
        air.add(1.0F, air_of(share * media.emission, media.height, media.half, layout_.toTexels(vec2f{pixel} + 0.5F)));
    }
    if (const vec2u pixel = pixelOf(texel); isAir(in_, pixel)) {
        // It hides the sky, and air doesn't
        const f32 half = 0.5F * thickness(in_.occluder[pixel]);
        air.add(1.0F, air_of(glm::max(vec3f{0.0F}, in_.emission[pixel] - in_.sky), in_.position(pixel).z - half, half, place));
    }
    cutAir(texel, air);
    air.pack();
    air_[0][texel] = air;
}

/// Light inside of things doesn't get out.
void CascadePictures::cutAir(vec2u texel, Air& air) const {
    const f32 weight = brightness(air.light);
    if (weight <= 0.0F) {
        return;
    }
    const vec2f at = vec2f{texel} + 0.5F;
    const f32 ray_z = ray(at).z;
    const f32 top = in_.view.eye().z + (ray_z / invDepth(texel, at, ray_z));
    const f32 height = air.height * (AIR_UNITS / weight);
    const f32 half = std::max(1e-3F, air.half * (AIR_UNITS / weight));
    const f32 above = std::clamp(height + half - top, 0.0F, 2.0F * half);
    const f32 below = std::clamp(top - solid_[texel].thick - (height - half), 0.0F, 2.0F * half);
    const f32 part = std::min(1.0F, (above + below) / (2.0F * half));
    if (part > 0.999F) {
        return;
    }
    const f32 middle = ((above * (height + half - (0.5F * above))) + (below * (height - half + (0.5F * below)))) / std::max(1e-6F, above + below);
    air.light *= part;
    air.at *= part;
    air.height = middle * weight * part / AIR_UNITS;
    air.half = half * part * weight * part / AIR_UNITS;
}

void CascadePictures::halve() {
    const Picture<Air>& from = air_.back();
    Picture<Air> to{from.size() / 2U};
    forTexels(to.size(), [&](vec2u texel) {
        Air& all = to[texel];
        for (const vec2u corner : {vec2u{0, 0}, vec2u{1, 0}, vec2u{0, 1}, vec2u{1, 1}}) {
            all.add(0.25F, from[(texel * 2U) + corner]);
        }
        all.pack();
    });
    air_.push_back(std::move(to));
}

CascadePictures::Air CascadePictures::airAt(vec2f at, u32 mip) const {
    const Picture<Air>& picture = air_[mip];
    const vec2f place = (at / as<f32>(1U << mip)) - 0.5F;
    const vec2f low = glm::floor(place);
    const vec2f part = place - low;
    Air ret;
    for (const vec2i corner : {vec2i{0, 0}, vec2i{1, 0}, vec2i{0, 1}, vec2i{1, 1}}) {
        if (const vec2i index = vec2i{low} + corner; picture.contains(index)) {
            ret.add((corner.x == 1 ? part.x : 1.0F - part.x) * (corner.y == 1 ? part.y : 1.0F - part.y), picture[vec2u{index}]);
        }
    }
    return ret;
}

void CascadePictures::findOutside(const Scene& scene) {
    for (const Glow& glow : scene.glows) {
        const vec3f at = in_.view.project(glow.center);
        if (at.z <= 1.0F) {
            continue;
        }
        const vec2f place = layout_.toTexels(vec2f{at});
        const f32 radius = 0.775F * glow.half.x / texel_size_;  // An even line that is as wide as a ball
        if (const f32 share = outsideShare(place, radius, layout_.size); share > 0.001F) {
            outside_.push_back({.intensity = glow.intensity * share, .center = glow.center, .place = place, .half = glow.half.z});
        }
    }
    // The strongest ones, when there are too many
    const usize most = std::min(outside_.size(), as<usize>(MOST_OUTSIDE));
    std::ranges::partial_sort(outside_, outside_.begin() + as<isize>(most), std::greater{}, [](const Outside& light) { return brightness(light.intensity); });
    outside_.resize(most);
}
}  // namespace mle::light
