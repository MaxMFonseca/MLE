#ifndef MLE_SHADERS_CASCADES_GLSL
#define MLE_SHADERS_CASCADES_GLSL

// What all passes of the radiance cascades need. mle/shaders/cascades.h and CascadeMath.h explain how they work.
#include "mle/shaders/cascades.h"
#include "mle/shaders/color.glsl"
#include "mle/shaders/heap.glsl"
#include "mle/shaders/normal.glsl"
#include "mle/shaders/view.h"

MLE_VIEW(CascadeData, rc)

const float PI = 3.14159265;
// Stands for endless, because compilers may think that there is nothing endless.
const float ENDLESS = 1e30;
const float ENDLESS_HALF = 65504;  // In an image with half floats
const float FARTHEST = 1000;       // As if there was something where nobody has drawn

float brightness(vec3 color) { return color.r + color.g + color.b; }
float pow2(float x) { return x * x; }

// ---- Numbers with 11, 11 and 10 bits, rounded to the nearest one. What an image makes of others can be different on each card.
uint packSmall(float v, int bits) {
    v = min(max(v, 0), 65536 - exp2(15 - bits));
    const int exponent = max(int(floatBitsToUint(v) >> 23) - 127, -14);
    const float scale = uintBitsToFloat(uint(bits - exponent + 127) << 23);
    return packHalf2x16(vec2(roundEven(v * scale) / scale, 0)) >> (10 - bits);
}
uint packColor(vec3 v) { return packSmall(v.r, 6) | packSmall(v.g, 6) << 11 | packSmall(v.b, 5) << 22; }
vec3 unpackColor(uint v) {
    return vec3(unpackHalf2x16((v & 0x7FF) << 4 | (v & 0x3FF800) << 9), unpackHalf2x16((v >> 22) << 5).x);
}
vec3 packedColor(vec3 v) { return unpackColor(packColor(v)); }

// ---- The camera. Places are in pixels, or in texels of the small pictures.
vec2 toTexels(vec2 px) { return (px + vec2(rc.shift)) / float(rc.texel); }
// What is seen there in some depth is at rc.eye + ray * depth.
vec3 pixelRay(vec2 px) {
    const vec2 slope = (px - rc.shake - 0.5 * vec2(rc.extent)) / rc.focal;
    return rc.forward + slope.x * rc.right - slope.y * rc.up;
}
vec3 texelRay(vec2 at) { return pixelRay(at * float(rc.texel) - vec2(rc.shift)); }
vec2 project(vec3 pos) {
    const vec3 rel = pos - rc.eye;
    return rc.shake + 0.5 * vec2(rc.extent) + rc.focal * vec2(dot(rel, rc.right), -dot(rel, rc.up)) / dot(rel, rc.forward);
}
// How the place in the picture changes when something moves by dir
vec2 projectDirection(vec3 pos, vec3 dir) {
    const vec3 rel = pos - rc.eye;
    const float depth = dot(rel, rc.forward);
    const vec2 place = vec2(dot(rel, rc.right), -dot(rel, rc.up));
    const vec2 move = vec2(dot(dir, rc.right), -dot(dir, rc.up));
    return (move * depth - place * dot(dir, rc.forward)) * (rc.focal / (depth * depth));
}
ivec2 insidePicture(ivec2 pixel) { return clamp(pixel, ivec2(0), rc.extent - 1); }
ivec2 pixelOf(ivec2 texel) { return insidePicture(texel * rc.texel + rc.texel / 2 - rc.shift); }
bool isInside(vec2 at) { return all(greaterThanEqual(at, vec2(0))) && all(lessThan(at, vec2(rc.size))); }

// What blocks light: OCCLUDER_
uint occluderAt(ivec2 pixel) { return uint(mleFetch2D(rc.camera_normal, pixel, 0).a * 3 + 0.5); }
// The part of its own light that lights other things
vec3 emissionAt(ivec2 pixel) { return cleanLight(mleFetch2D(rc.camera_emission, pixel, 0).rgb) * mleFetch2D(rc.camera_extra, pixel, 0).g; }
bool isGround(ivec2 pixel) { return mleFetch2D(rc.depth, pixel, 0).r == mleFetch2D(rc.ground_depth, pixel, 0).r; }

// What a pixel shows. Things that glow are glowing air, and don't block anything: rays are too far apart to find small ones, and the light would go on
// and off when they move. The pictures of the air have a size for each distance, so nothing gets lost there.
struct Seen {
    vec3 emission;
    bool air;
    bool ground;  // Or what is behind grass and air
};
Seen seenAt(ivec2 pixel) {
    const uint kind = occluderAt(pixel);
    const bool ground = isGround(pixel);
    const vec3 emission = kind == OCCLUDER_NONE ? vec3(0) : emissionAt(pixel);
    const bool air = !ground && emission != vec3(0);
    return Seen(emission, air, ground || air || kind == OCCLUDER_NONE);
}
// All pixels of a texel, from 0 to the square of rc.texel. At the border of the picture some are there more than once.
ivec2 pixelIn(ivec2 texel, int i) { return insidePicture(texel * rc.texel - rc.shift + ivec2(i % rc.texel, i / rc.texel)); }

ivec2 probeTexel(CascadeLevelData level, ivec2 index) { return clamp(level.first + index * level.spacing, ivec2(0), rc.size - 1); }

// 1 / depth
float nearAt(TexId depth, ivec2 pixel) { return max(mleFetch2D(depth, pixel, 0).r / rc.near, 1 / FARTHEST); }
vec3 positionAt(TexId depth, ivec2 pixel) { return rc.eye + pixelRay(vec2(pixel) + 0.5) / nearAt(depth, pixel); }
// The place in the world that is seen there in some height. No camera of this kind looks above the horizon.
vec3 atHeight(vec2 at, float z) {
    const vec3 through = texelRay(at);
    return rc.eye + through * ((z - rc.eye.z) / min(through.z, -1e-3));
}

// The surface itself, without the small bumps that a normal map adds. 1 / depth is linear on a flat surface, so the side where that is true belongs
// to it.
vec3 flatNormal(TexId depth, ivec2 pixel) {
    const float here = nearAt(depth, pixel);
    const vec3 pos = pixelRay(vec2(pixel) + 0.5) / here;
    vec3 along[2];
    for (int i = 0; i < 2; ++i) {
        const ivec2 unit = i == 0 ? ivec2(0, 1) : ivec2(1, 0);
        const ivec2 back = insidePicture(pixel - unit);
        const ivec2 on = insidePicture(pixel + unit);
        const float back1 = nearAt(depth, back);
        const float on1 = nearAt(depth, on);
        const float bend_back = abs(here + nearAt(depth, insidePicture(pixel - 2 * unit)) - 2 * back1);
        const float bend_on = abs(here + nearAt(depth, insidePicture(pixel + 2 * unit)) - 2 * on1);
        const bool use_back = on == pixel || (back != pixel && bend_back < bend_on);
        along[i] = use_back ? pos - pixelRay(vec2(back) + 0.5) / back1 : pixelRay(vec2(on) + 0.5) / on1 - pos;
    }
    return normalize(cross(along[0], along[1]));
}

// 1 / depth of a flat floor is this * ray.z. The small pictures only have what is different from it, so half floats are exact enough.
float floorNear() {
    const ivec2 middle = rc.extent / 2;
    return nearAt(rc.ground_depth, middle) / min(pixelRay(vec2(middle) + 0.5).z, -1e-3);
}
// ---- Glowing air: light, and what else there is multiplied with its brightness
struct Air {
    vec3 light;
    vec4 shape;  // Height, half of its size, and place
};
Air packedAir(Air air) {
    const float exact = brightness(air.light);
    if (!(exact > 0)) {
        return Air(vec3(0), vec4(0));
    }
    const vec3 light = packedColor(air.light * min(1, AIR_BRIGHTEST / exact));
    return Air(light, air.shape * (brightness(light) / exact));
}
#endif
