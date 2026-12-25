#include "mle/shaders/heap.glsl"
#include "shaders/mix.h"

MLE_PUSH(MixPC, pc)
#define mix_ pc.mix.data[0]
const u32 ROW = 8;  // Of a buffer

u32 valueOf(u32 pixel) { return uint(uintBitsToFloat(pixel) * 256.0); }
u32 pixelOf(u32 value) { return floatBitsToUint(float(value % 256) * (1.0 / 256.0)); }

u32 bitsOf(u32 kind, vec4 color) { return kind == MIX_RGBA8 ? packUnorm4x8(color) : floatBitsToUint(color.r); }
vec4 colorOf(u32 kind, u32 bits) { return kind == MIX_RGBA8 ? unpackUnorm4x8(bits) : vec4(uintBitsToFloat(bits)); }

u32 read(MixFrom from, uvec2 at) {
    const vec2 uv = (vec2(at) + 0.5) / vec2(from.size);
    if (from.kind == MIX_BUFFER) {
        return from.pixels.data[(at.y * ROW) + at.x];
    } else if (from.kind == MIX_UINT) {
        return mleFetch2DUint(from.image, ivec2(at), int(from.mip)).r;
    } else if (from.array != 0) {
        return bitsOf(from.kind, mleTex2DArray(from.image, NEAREST_CLAMP, vec3(uv, from.layer), from.mip));
    }
    return bitsOf(from.kind, mleTex2D(from.image, NEAREST_CLAMP, uv, from.mip));
}

u32 newValue(uvec2 pixel) {
    u32 ret = mix_.add + pixel.x + (3 * pixel.y);
    for (u32 i = 0; i < mix_.froms; ++i) {
        MixFrom from = mix_.from[i];
        ret += (i + 1) * valueOf(read(from, pixel % from.size));
    }
    return ret;
}
