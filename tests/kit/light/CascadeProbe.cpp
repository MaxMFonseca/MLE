#include "CascadeProbe.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "WorldReference.h"

namespace mle::light {
using namespace cascades;

namespace {
/// Angle of a vector, 0 to 1 for the full circle.
f32 turnOf(vec2f v) {
    const f32 turn = std::atan2(v.y, v.x) / glm::two_pi<f32>();
    return turn < 0.0F ? turn + 1.0F : turn;
}

/// Tangent of the angle above the horizontal.
f32 tangentOf(vec3f v) {
    return v.z / std::max(0.02F, glm::length(vec2f{v}));
}

/// Part of the sky above a horizon with this tangent, with light from above counting more. 1 is all of it.
f32 skyAbove(f32 tangent) {
    return 1.0F / (1.0F + (tangent * tangent));
}
}  // namespace

void CascadeProbe::LightSum::add(const Light& light) {
    // Near ones count more, so that the middle is right for the direction
    const f32 far = std::max(0.01F, glm::length(light.at));
    const f32 w = brightness(light.energy) / far;
    energy += light.energy;
    at += w * light.at;
    height += w * light.height;
    squares += w * ((light.spread * light.spread) + (far * far));
    flat += light.flat ? w : 0.0F;
    weight += w;
    distance += w * far;
}

void CascadeProbe::LightSum::add(const LightSum& other) {
    energy += other.energy;
    at += other.at;
    height += other.height;
    squares += other.squares;
    flat += other.flat;
    weight += other.weight;
    distance += other.distance;
}

CascadeProbe::Light CascadeProbe::LightSum::average(f32 ground) const {
    if (weight <= 0.0F) {
        return {};
    }
    const f32 far = distance / weight;
    return {.energy = packedColor(0.5F * energy),
            .at = {halfFloat(at.x / weight), halfFloat(at.y / weight)},
            .height = halfFloat((height / weight) - ground) + ground,
            .spread = halfFloat(std::sqrt(std::max(0.0F, (squares / weight) - (far * far)))),
            .flat = flat > 0.5F * weight};
}

CascadeProbe::CascadeProbe(const Inputs& in, const CascadePictures& pictures, u32 level, const Cascades::Grid* next) :
    in_(in),
    pictures_(pictures),
    level_(pictures.layout().level[level]),
    next_level_(next != nullptr ? &pictures.layout().level[level + 1] : nullptr),
    next_(next),
    first_(level == 0),
    width_(glm::two_pi<f32>() / as<f32>(level_.dirs)),
    eye_(in.view.eye()),
    light_(vec3f{0.0F}, width_) {
    slices_.reserve(level_.dirs);
}

void CascadeProbe::trace(vec2u texel) {
    const vec2u pixel = pictures_.pixelOf(texel);
    probe_ = {.pos = in_.position(pixel), .normal = pictures_.surface()[texel].normal, .place = pictures_.layout().toTexels(vec2f{pixel} + 0.5F)};
    if (pictures_.surface()[texel].ground && in_.depth[pixel] != in_.ground[pixel]) {
        probe_.normal = pictures_.flatNormal(in_.depth, pixel);  // On grass or on something that glows, which the small pictures leave out
    }
    probe_.ground = groundBelow(probe_.pos);
    depth_ = in_.depth[pixel];
    light_ = ProbeLight{probe_.normal, width_};

    slices_.clear();
    found_.assign(level_.dirs, {});
    for (u32 d = 0; d < level_.dirs; ++d) {
        slices_.push_back(slice(as<f32>(d) + 0.5F));
        march(d);
    }
    // Here all threads of the group wait for each other
    addOutside();
    findAround();
    for (u32 d = 0; d < level_.dirs; ++d) {
        mergeLights(d);
        mergeSky(d);
    }
}

Slice CascadeProbe::slice(f32 direction) const {
    return {in_.view, probe_.pos, pictures_.ray(probe_.place), depth_, direction / as<f32>(level_.dirs), as<f32>(pictures_.layout().texel)};
}

/// The place in the world that is seen there in some height.
vec3f CascadeProbe::atHeight(vec2f place, f32 z) const {
    const vec3f through = pictures_.ray(place);
    return eye_ + (through * ((z - eye_.z) / through.z));
}

/// The picture knows the ground behind a thing, not below it. One look from there is enough.
f32 CascadeProbe::groundBelow(vec3f pos) const {
    const auto height_at = [&](vec2f px) {
        const vec2u pixel{glm::clamp(vec2i{glm::floor(px)}, vec2i{0}, vec2i{in_.view.extent()} - 1)};
        return eye_.z + (in_.view.ray(vec2f{pixel} + 0.5F).z * in_.ground[pixel]);
    };
    const f32 behind = height_at(vec2f{in_.view.project(pos)});
    return height_at(vec2f{in_.view.project({vec2f{pos}, behind})});
}

CascadeProbe::Between CascadeProbe::between(vec3f v) const {
    const vec3f to_camera = slices_.front().to_camera;
    const auto [x, y] = axesAround(to_camera);
    const vec2f aside{glm::dot(v, x), glm::dot(v, y)};
    f32 turn = (turnOf(aside) * as<f32>(level_.dirs)) - 0.5F;
    turn += turn < 0.0F ? as<f32>(level_.dirs) : 0.0F;
    const u32 first = std::min(as<u32>(turn), level_.dirs - 1);
    const f32 a = std::max(0.02F, glm::length(aside));
    return {.first = first, .second = (first + 1) % level_.dirs, .part = turn - as<f32>(first), .a = a, .c = glm::dot(v, to_camera) / a};
}

// ---------------------------------------------------------------- What this cascade finds itself
/// Walks over the small pictures.
void CascadeProbe::march(u32 d) {
    const Slice& s = slices_[d];
    Found& found = found_[d];
    const f32 texel_step = 1.0F / std::max(std::abs(s.move.x), std::abs(s.move.y));
    const i32 axis = std::abs(s.move.x) > std::abs(s.move.y) ? 0 : 1;
    Walk walk{level_, probe_.place[axis], s.move[axis], texel_step};

    Blocked blocked;
    if (const f32 rest = walk.u - (0.5F * walk.length); first_ && rest > 0.05F) {
        addAir(s, blocked, 0.667F * rest, 0.5F * rest * rest, walk.length, found);  // The piece of the picture before the first step
    }
    Last last;
    if (const vec2f at = probe_.place + (s.move * (walk.look() - walk.length)); pictures_.contains(at)) {
        last = {.any = true, .texel = vec2u{at}, .top = -inf<f32>()};
    }

    bool handed_over = false;
    for (; walk.u < level_.end; walk.next()) {
        const vec2f look = probe_.place + (s.move * walk.look());
        Step step{.u = walk.u, .length = walk.length, .at = probe_.place + (s.move * walk.u), .texel = vec2u{look}};
        if (!pictures_.contains(look)) {
            // The mips of a glow at the border reach out of the picture
            addAir(s, blocked, step.u, step.u * step.length, step.length, found);
            break;
        }
        if (!handed_over && step.u > level_.ramp_from) {
            found.blocked = blocked;
            handed_over = true;
        }
        step.ray = s.ray + (s.ray_step * step.u);
        if (brightness(pictures_.airAt(step.at, AIR_MIPS - 1).light) > 0.0F) {
            addAir(s, blocked, step.u, step.u * step.length, step.length, found);
        }

        step.inv_depth = pictures_.invDepth(step.texel, step.at, step.ray.z);
        step.z = eye_.z + (step.ray.z / step.inv_depth);
        if (step.u > level_.known && !handed_over && !first_) {
            addGround(s, step, found);
        }
        const Blocked::Part part = addSurface(s, step, last, blocked, handed_over, found);
        if (part.to > blocked.horizon() + 1e-4F) {
            blocked.add(part);
        }
        last = {.any = true, .texel = step.texel, .top = step.z, .bottom = step.z - pictures_.solid()[step.texel].thick};
    }
    if (!handed_over) {
        found.blocked = blocked;
    }
}

/// Glowing air at one step. area: of the picture that the step stands for, for one radian.
void CascadeProbe::addAir(const Slice& s, const Blocked& blocked, f32 u, f32 area, f32 length, Found& found) {
    // The first cascade takes two samples, half the distance between two rays apart: together with those of the other rays they cover the picture evenly,
    // so there are no spokes. How much each of two mips counts depends on the place of the light that it has, not on the sample. So all samples that find
    // a light agree about it, and together they get as much as there is, at every distance: there are no rings.
    const u32 mip = airMip(level_, u);
    const vec2f middle = 0.5F * vec2f{pictures_.layout().size};
    const vec2f across = vec2f{-s.move.y, s.move.x} * (0.25F * width_ * u);
    const auto sample = [&](vec2f at, f32 weight) {
        CascadePictures::Air ret;
        for (const u32 one : {mip, mip + 1}) {
            const auto air = pictures_.airAt(at, one);
            if (const f32 light = brightness(air.light); light > 0.0F) {
                const f32 mix = airMix(level_, glm::length((air.at * (AIR_TEXELS / light)) + middle - probe_.place), mip);
                ret.add(weight * (one == mip ? 1.0F - mix : mix), air);
            }
        }
        return ret;
    };
    const vec2f at = probe_.place + (s.move * u);
    auto air = sample(first_ ? at - across : at, first_ ? 0.5F : 1.0F);
    if (first_) {
        air.add(1.0F, sample(at + across, 0.5F));
    }
    const f32 light = brightness(air.light);
    if (light <= 0.0F) {
        return;
    }

    const vec2f place = (air.at * (AIR_TEXELS / light)) + middle;
    const vec3f v = atHeight(place, std::min(air.height * (AIR_UNITS / light), eye_.z - 1.0F)) - probe_.pos;
    const f32 up = glm::dot(v, s.to_camera);
    const f32 a = std::sqrt(std::max(4e-4F, glm::dot(v, v) - (up * up)));
    const f32 c = up / a;
    const f32 around = std::max(1e-3F, air.half * (AIR_UNITS / light)) / (s.to_camera.z * a);
    // It is a line towards the camera. The integral of direction / distance^2 over all of it that is seen: to the camera and to the side
    vec2f seen{0.0F};
    blocked.open(c - around, c + around, [&](f32 lo, f32 hi) { seen += vec2f{sinOf(lo) - sinOf(hi), cosOf(hi) - cosOf(lo)}; });
    const f32 distance = glm::length(place - probe_.place);
    const f32 weight = share(level_, distance);
    if (seen.y <= 0.0F || weight <= 0.0F) {
        return;
    }
    const vec3f through = pictures_.ray(place);
    const f32 texel = s.to_side * (v.z + probe_.pos.z - eye_.z) / through.z;  // World units there
    const f32 size = texel * texel * area * glm::length(s.ray) / glm::length(through);
    const vec3f energy = air.light * (weight * size * glm::length(seen) / (2.0F * around * a * a));
    const vec3f to = v + (s.to_camera * (((seen.x / seen.y) - c) * a));
    if (first_) {
        light_.add(energy, glm::normalize(to));
    } else {
        addLight(found, {.energy = energy, .at = place - probe_.place, .height = probe_.pos.z + to.z, .spread = 0.3F * length}, tangentOf(to), distance);
    }
}

/// Average radiance of the ground and everything on it, by the angle under which it is seen from a bit above.
void CascadeProbe::addGround(const Slice& s, const Step& step, Found& found) const {
    const auto& surface = pictures_.surface()[step.texel];
    const f32 a = step.u * s.to_side / step.inv_depth;
    const f32 down = std::max(probe_.pos.z, probe_.ground + LIFT) - step.z;
    const f32 sin = std::max(0.0F, down / std::sqrt((a * a) + (down * down)));
    if (found.ground_all == 0.0F) {
        found.ground_all = sin;
        found.ground_rest = sin;
    }
    if (sin < found.ground_rest) {
        const bool seen = surface.ground || down * surface.normal.z > a * glm::dot(surface.normal, s.side);
        found.ground += (found.ground_rest - sin) * (seen ? surface.source - surface.emission : vec3f{0.0F});
        found.ground_rest = sin;
    }
}

Blocked::Part CascadeProbe::addSurface(const Slice& s, const Step& step, const Last& last, const Blocked& blocked, bool handed_over, Found& found) {
    const auto& solid = pictures_.solid()[step.texel];

    // It covers everything from the near end of the step to its far end, and what is below that down to its thickness
    const f32 half = 0.5F * step.length;
    const f32 more = half * (glm::dot(solid.slope, s.move) + (pictures_.floorInv() * s.ray_step.z));
    f32 inv_near = step.inv_depth - more;
    f32 inv_far = step.inv_depth + more;
    // When this surface gets below the last one within a step, there is an edge between them, and both end where they meet. Otherwise the side of a wall
    // would reach over its top and hide the light from it
    if (last.any) {
        const auto last_at = [&](f32 on) { return pictures_.invDepth(last.texel, step.at + (s.move * on), step.ray.z + (s.ray_step.z * on)); };
        if (step.inv_depth + (2.0F * more) < last_at(step.length)) {
            inv_near = std::min(inv_near, last_at(-half));
            inv_far = std::min(inv_far, last_at(half));
        }
    }
    const vec2f ends{s.at(std::max(0.5F * half, step.u - half), inv_near), s.at(step.u + half, inv_far)};
    const Blocked::Part part{.from = -inf<f32>(), .to = std::max(ends.x, ends.y), .near = step.inv_depth / (step.u * s.to_side)};
    if (part.to <= blocked.horizon() + 1e-4F) {
        return part;
    }

    f32 back = -inf<f32>();
    if (solid.thick != inf<f32>()) {
        const f32 bottom = step.z - solid.thick;
        back = s.at(step.u, step.ray.z / (bottom - eye_.z));
        if (last.any && last.bottom != -inf<f32>() && bottom <= last.top + TOUCH && last.bottom <= step.z + TOUCH) {
            back = std::min(back, s.at(step.u, step.ray.z / (last.bottom - eye_.z)));  // Neighbours that touch leave no gap
        }
    }
    addSurfaceLight(s, step, blocked, back, ends, handed_over, found);
    return {.from = back, .to = part.to, .near = part.near};
}

void CascadeProbe::addSurfaceLight(const Slice& s, const Step& step, const Blocked& blocked, f32 back, vec2f ends, bool handed_over, Found& found) {
    const auto& surface = pictures_.surface()[step.texel];
    const f32 weight = share(level_, step.u);
    if (weight <= 0.0F || surface.source == vec3f{0.0F}) {
        return;
    }

    // The camera sees only one side. The other one glows as well, and what the sun does there is guessed from this side
    const f32 plane = -glm::dot(surface.normal, s.side) / std::max(1e-3F, glm::dot(surface.normal, s.to_camera));
    const f32 cos = std::max(0.0F, -glm::dot(vec2f{s.side}, vec2f{in_.sun_dir})) / glm::length(vec2f{s.side});
    const vec3f other_side = surface.emission + ((surface.source - surface.emission) * (cos / std::max(FLATTEST, glm::dot(surface.normal, in_.sun_dir))));
    const auto radiance = [&](f32 lo, f32 hi) {
        return !surface.ground && std::min(hi, 1e4F) + std::max(lo, -1e4F) > 2.0F * plane ? other_side : surface.source;
    };
    const auto add = [&](f32 from, f32 to, vec3f light, bool flat) {
        if (from < to && light != vec3f{0.0F}) {
            const f32 c = (cosOf(from) + cosOf(to)) / std::max(1e-4F, sinOf(from) + sinOf(to));
            addLight(found,
                     {.energy = light * (weight * (cosOf(to) - cosOf(from))),
                      .at = s.move * step.u,
                      .height = probe_.pos.z + s.heightAt(step.u, c),
                      .spread = 0.3F * step.length,
                      .flat = flat},
                     flat ? std::min(-1e-3F, c - s.level) : c - s.level, step.u);
        }
    };
    const f32 lower_end = std::min(ends.x, ends.y);
    blocked.open(back, std::max(ends.x, ends.y), [&](f32 lo, f32 hi) {
        const f32 below = std::min(hi, s.level);
        const f32 above = std::max(lo, s.level);
        if (first_) {
            // Below the horizontal the next cascade knows everything but what glows
            light_.addRange(s, lo, below, (surface.emission * weight) + (handed_over ? vec3f{0.0F} : radiance(lo, below) - surface.emission));
            light_.addRange(s, above, hi, radiance(above, hi) * weight);
            return;
        }
        add(std::max(lo, lower_end), below, surface.emission, true);
        // What is lower than the first texel is nearer than this cascade begins
        add(blocked.horizon() == -inf<f32>() ? std::max(above, lower_end) : above, hi, radiance(above, hi), false);
    });
}

/// Lights outside of the picture. Each cascade adds those that are as far away as its rays go.
void CascadeProbe::addOutside() {
    const f32 begin = first_ ? 0.0F : level_.known - (1.5F * as<f32>(level_.spacing));
    for (const auto& light : pictures_.outside()) {
        const vec2f at = light.place - probe_.place;
        const f32 distance = glm::length(at);
        const f32 weight = share(level_, distance);
        if (weight <= 0.0F || distance < begin) {
            continue;
        }
        const vec3f v = light.center - probe_.pos;
        const Between rays = between(v);
        const f32 size = std::max(0.02F, light.half) / (rays.a * slices_.front().to_camera.z);
        const vec3f energy = light.intensity * (weight / (width_ * glm::dot(v, v)));
        for (const auto [d, part] : {std::pair{rays.first, 1.0F - rays.part}, std::pair{rays.second, rays.part}}) {
            const f32 open = part * found_[d].blocked.openShare(rays.c - size, rays.c + size);
            if (open <= 0.0F) {
                continue;
            }
            if (first_) {
                light_.add(energy * open, glm::normalize(v));
            } else {
                addLight(found_[d], {.energy = energy * open, .at = at, .height = light.center.z, .spread = 0.6F}, tangentOf(v), distance);
            }
        }
    }
}

// ---------------------------------------------------------------- What the next cascade has found
void CascadeProbe::findAround() {
    if (next_ == nullptr) {
        return;
    }
    const auto spacing = as<f32>(next_level_->spacing);
    const f32 to_plane = 1.0F / (spacing * pictures_.texelSize());
    const vec2f place = (probe_.place - vec2f{next_level_->first} - 0.5F) / spacing;
    const vec2i first{glm::floor(place)};
    const vec2f part = place - vec2f{first};
    f32 all = 0.0F;
    for (u32 k = 0; k < 4; ++k) {
        const vec2i corner{k & 1U, k >> 1U};
        const vec2u index{glm::clamp(first + corner, vec2i{0}, vec2i{next_level_->size} - 1)};
        around_.probes[k] = (as<usize>(index.y) * next_level_->size.x) + index.x;
        const vec2f close = 1.0F - glm::abs(vec2f{corner} - part);
        const f32 off = glm::dot(probe_.normal, next_->probes[around_.probes[k]].pos - probe_.pos) * to_plane;
        around_.weights[k] = (std::max(0.0F, close.x * close.y) + 1e-6F) * planeWeight(off);
        all += around_.weights[k];
    }
    // On flat ground the last of the four always has 1/16, and that isn't worth its work. All of them lose their weight slowly, so that nothing jumps
    f32 rest = 0.0F;
    for (f32& weight : around_.weights) {
        weight /= all;
        weight *= std::clamp((weight - LEAST_WEIGHT) * WEIGHT_SLOPE, 0.0F, 1.0F);
        rest += weight;
    }
    for (f32& weight : around_.weights) {
        weight /= rest;
    }
}

void CascadeProbe::mergeLights(u32 d) {
    for (u32 k = 0; k < 4 && next_ != nullptr; ++k) {
        if (around_.weights[k] <= 0.0F) {
            continue;
        }
        // Its rays are averages of two directions, so there are as many of them as directions here
        const Probe& from = next_->probes[around_.probes[k]];
        const Ray& ray = next_->rays[(around_.probes[k] * level_.dirs) + d];
        for (const Light& light : ray.lights) {
            mergeLight(d, from, light, false, around_.weights[k]);
        }
        mergeLight(d, from, ray.cover, true, around_.weights[k]);
    }
}

/// Brings a light from a probe of the next cascade to this one.
void CascadeProbe::mergeLight(u32 d, const Probe& from, const Light& light, bool cover, f32 weight) {
    if (brightness(light.energy) <= 0.0F) {
        return;
    }
    const vec2f place = from.place + light.at;
    vec2f at = place - probe_.place;
    // This probe has found the light of everything that is near in the picture itself, and until the ramp begins everything that covers
    const f32 distance = std::max(1e-3F, glm::length(at + (light.at * std::min(1.0F, light.spread * light.spread / glm::dot(light.at, light.at)))));
    const f32 around = std::max(0.01F, 1.73F * light.spread);  // Half its width when it is even
    const f32 part = cover ? std::clamp((distance + around - level_.ramp_from) / (2.0F * around), 0.0F, 1.0F) : restAfter(level_, distance, around);
    if (part <= 0.0F) {
        return;
    }

    vec3f pos = atHeight(place, light.height);
    const vec3f from_there = pos - from.pos;
    f32 scale = glm::dot(from_there, from_there) / std::max(1e-4F, glm::dot(pos - probe_.pos, pos - probe_.pos));
    if (light.flat) {
        // Wide ground: the middle of the part that this probe hasn't found, not of the whole light
        const f32 far = std::max(1e-3F, glm::length(at));
        at *= 0.5F * (std::max(far - around, std::min(level_.ramp_from, far + around)) + far + around) / far;
        pos = atHeight(probe_.place + at, light.height);
    }
    const vec3f v = pos - probe_.pos;
    if (cover && v.z <= 0.0F) {
        return;
    }
    if (light.flat && v.z * from_there.z > 0.0F) {
        scale *= std::sqrt(scale) * std::min(4.0F, v.z / from_there.z);  // And it is seen from the side: height / distance^3
    }
    // What hides it is between the two rays next to its real direction. Glowing ground lies on the horizon, only what is above it can hide it
    const Between rays = between(v);
    const f32 size = LIGHT_SIZE / (rays.a * slices_.front().to_camera.z);
    const f32 lo = light.flat ? rays.c : rays.c - size;
    const f32 open = glm::mix(found_[rays.first].blocked.openShare(lo, rays.c + size), found_[rays.second].blocked.openShare(lo, rays.c + size), rays.part);
    if (open <= 0.0F) {
        return;
    }
    const vec3f energy = light.energy * (weight * part * open * scale);
    if (first_) {
        light_.add(cover ? in_.sky * -energy.r : energy, glm::normalize(v));
        return;
    }
    const Light here{.energy = energy, .at = at, .height = light.height, .spread = light.spread, .flat = light.flat};
    if (cover) {
        found_[d].cover.add(here);
    } else {
        addLight(found_[d], here, tangentOf(v), glm::length(at));
    }
}

/// Horizon, sky, and what is below the horizontal.
void CascadeProbe::mergeSky(u32 d) {
    const Slice& s = slices_[d];
    Found& found = found_[d];
    const Blocked& blocked = found.blocked;
    const f32 lowest = std::max(0.0F, blocked.horizon() - s.level);
    const f32 own_above = skyAbove(lowest);
    const f32 own_near = lowest > 0.0F ? 1.0F / s.texelsTo(blocked.near(), blocked.horizon()) : 0.0F;
    f32 above = own_above;
    f32 near = (1.0F - own_above) * own_near;  // Of the horizon, weighted with what is below it
    vec3f ground = in_.far_ground;
    if (next_ != nullptr) {
        above = 0.0F;
        near = 0.0F;
        ground = vec3f{0.0F};
        for (u32 k = 0; k < 4; ++k) {
            const f32 weight = around_.weights[k];
            if (weight <= 0.0F) {
                continue;
            }
            const Ray& ray = next_->rays[(around_.probes[k] * level_.dirs) + d];
            ground += weight * ray.ground;
            f32 above_here = own_above;
            f32 near_here = own_near;
            // Its horizon, seen from here
            const vec2f place = next_->probes[around_.probes[k]].place + (s.move / std::max(1e-6F, ray.near));
            const vec3f v = atHeight(place, ray.height) - probe_.pos;
            const f32 a = glm::dot(v, s.side);
            if (ray.near > 0.0F && a > 0.0F) {
                const f32 u = glm::length(place - probe_.place);
                const f32 tangent = v.z / (std::max(0.02F, a) * s.to_camera.z);
                if (tangent > lowest && u > level_.ramp_from) {
                    above_here = skyAbove(tangent);
                    near_here = 1.0F / u;
                }
                // Something that seems to float stands on the ground when the other probe sees no gap below it
                for (const Blocked::Part& part : blocked.floating()) {
                    if (part.from - s.level <= (1.1F * tangent) + 0.05F && skyAbove(std::max(0.0F, part.to - s.level)) < above_here) {
                        above_here = skyAbove(std::max(0.0F, part.to - s.level));
                        near_here = 1.0F / s.texelsTo(part.near, part.to);
                    }
                }
            }
            above += weight * above_here;
            near += weight * (1.0F - above_here) * near_here;
        }
    }

    const f32 horizon = std::sqrt(std::max(0.0F, (1.0F / std::max(1e-4F, above)) - 1.0F));
    if (first_) {
        blocked.open(s.level + horizon, inf<f32>(), [&](f32 from, f32 to) { light_.addRange(s, from, to, in_.sky); });
        blocked.open(-inf<f32>(), s.level, [&](f32 from, f32 to) { light_.addRange(s, from, to, ground); });
        return;
    }
    found.ground = found.ground_all > 0.0F ? (found.ground + (ground * found.ground_rest)) / found.ground_all : ground;
    found.hidden = 1.0F - above;
    found.near = near;
    for (const Blocked::Part& part : blocked.floating()) {
        if (part.from != inf<f32>() && part.to > s.level + horizon) {
            addCover(s, part, horizon, found);
        }
    }
}

/// As if it were a plate in the height of its upper end: it ends where that is seen under the lower end.
void CascadeProbe::addCover(const Slice& s, const Blocked::Part& part, f32 horizon, Found& found) const {
    const f32 bottom = std::max(part.from, s.level + horizon);
    const auto where = [&](f32 c) { return s.texelsTo(part.near * std::max(0.05F, (c - s.level) / std::max(0.05F, part.to - s.level)), c); };
    const f32 from = s.texelsTo(part.near, part.to);
    const f32 far = std::max(from, std::min(where(bottom), 2.0F * level_.reach));
    const f32 cos = 0.5F * (cosOf(part.to) + cosOf(bottom));
    const f32 middle = std::clamp(where(cos / std::sqrt(1.0F - (cos * cos))), from, far);
    const f32 spread = 0.29F * (far - from);
    // Whoever reads it moves it outwards, because near parts count more in other lights. Here is nothing to correct, so the opposite comes first
    const f32 inwards = 1.0F / (1.0F + (spread * spread / std::max(1e-4F, middle * middle)));
    found.cover.add({.energy = {cosOf(part.to) - cosOf(bottom), 0.0F, 0.0F},
                     .at = s.move * (middle * inwards),
                     .height = probe_.pos.z + s.heightAt(from, part.to),
                     .spread = spread});
}

Cascades::Ray CascadeProbe::ray(u32 index) const {
    const Found& a = found_[as<usize>(index) * 2];
    const Found& b = found_[(as<usize>(index) * 2) + 1];
    const auto both = [&](LightSum sum, const LightSum& other) {
        sum.add(other);
        return sum.average(probe_.ground);
    };
    Ray ret;
    for (usize n = 0; n < SLOTS; ++n) {
        ret.lights[n] = both(a.lights[n], b.lights[n]);
    }
    ret.cover = both(a.cover, b.cover);
    ret.ground = packedColor(0.5F * (a.ground + b.ground));
    const f32 hidden = 0.5F * (a.hidden + b.hidden);
    if (hidden > 1e-3F && a.near + b.near > 0.0F) {
        const Slice middle = slice(as<f32>((index * 2) + 1));
        ret.near = halfFloat(0.5F * (a.near + b.near) / hidden);
        const f32 tangent = std::sqrt(hidden / std::max(1e-4F, 1.0F - hidden));
        ret.height = halfFloat(probe_.pos.z + middle.heightAt(1.0F / ret.near, middle.level + tangent) - probe_.ground) + probe_.ground;
    }
    return ret;
}
}  // namespace mle::light
