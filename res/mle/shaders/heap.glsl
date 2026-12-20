#ifndef MLE_SHADERS_HEAP_GLSL
#define MLE_SHADERS_HEAP_GLSL

// All images of the engine by their numbers, and what else C++ gives to a shader. Nobody else writes layout(set = ...).
//
//   #version 460
//   #extension GL_GOOGLE_include_directive : require
//   #include "mle/shaders/heap.glsl"
//   #include "shaders/blur.h"  // struct BlurPC and struct Camera, also for C++
//
//   MLE_PUSH(BlurPC, pc)      // From Commands::push()
//   MLE_VIEW(Camera, camera)  // From Commands::view()
//
//   ... mleStore(pc.dst, pixel, mleTex2D(pc.src, LINEAR_CLAMP, uv));
//
// Number 0 is an image that is not there. Reading it gives a magenta checker, and writing into it does nothing.
//
// Write `return` after `discard`. The pixel is not drawn, but its shader can go on to help its neighbours. When it then reads a pointer or a buffer
// at a place that is not there, the card stops.

#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_texture_shadow_lod : require  // textureLod() for shadows in an array
#include "mle/shaders/shared.h"

#define MLE_PUSH(type, name) \
    layout(push_constant, scalar) uniform MlePush { type name; };
#define MLE_VIEW(type, name) \
    layout(set = 1, binding = 0, scalar) uniform MleView { type name; };

layout(set = 0, binding = 0) uniform sampler mle_samplers[MLE_SAMPLERS];
layout(set = 0, binding = 0) uniform samplerShadow mle_samplers_shadow[MLE_SAMPLERS];
layout(set = 0, binding = 1) uniform texture2D mle_2d[];
layout(set = 0, binding = 1) uniform texture2DArray mle_2d_array[];
layout(set = 0, binding = 1) uniform textureCube mle_cube[];
layout(set = 0, binding = 1) uniform utexture2D mle_2d_uint[];

// ---- Reading images ----
// These take the numbers of Image::tex(). Every pixel may use another one, but the function has to fit to the kind of image.

// For everything that GLSL can do with an image: textureGather(mleSampler2D(id, LINEAR_CLAMP), uv, 2), textureSize(mleTexture2D(id), mip)
#define mleTexture2D(id) mle_2d[nonuniformEXT(id)]
#define mleTexture2DArray(id) mle_2d_array[mleOr(id, MLE_MISSING_ARRAY)]
#define mleUtexture2D(id) mle_2d_uint[mleOr(id, MLE_MISSING_UINT)]
#define mleSampler2D(id, smp) nonuniformEXT(sampler2D(mleTexture2D(id), mle_samplers[nonuniformEXT(smp)]))
#define mleSampler2DArray(id, smp) nonuniformEXT(sampler2DArray(mleTexture2DArray(id), mle_samplers[nonuniformEXT(smp)]))
#define mleSamplerCube(id, smp) nonuniformEXT(samplerCube(mle_cube[mleOr(id, MLE_MISSING_CUBE)], mle_samplers[nonuniformEXT(smp)]))
#define mleSampler2DShadow(id) nonuniformEXT(sampler2DShadow(mle_2d[mleOr(id, MLE_MISSING_DEPTH)], mle_samplers_shadow[MLE_SHADOW]))
#define mleSampler2DArrayShadow(id) \
    nonuniformEXT(sampler2DArrayShadow(mle_2d_array[mleOr(id, MLE_MISSING_DEPTH_ARRAY)], mle_samplers_shadow[MLE_SHADOW]))
#define mleOr(id, missing) nonuniformEXT((id) != 0 ? (id) : (missing))

// Only fragment shaders know by themselves which mip fits: they compare the four pixels of a 2x2 block. So all four have to get here, and for
// cards from AMD with the same number. Where neighbours can differ, like in the materials of a terrain, say how uv changes, or the mip is random:
// mleTex2D(id, smp, uv, dFdx(uv), dFdy(uv)). The other shaders read the first mip, or the one they ask for.
vec4 mleTex2D(TexId id, u32 smp, vec2 uv) { return texture(mleSampler2D(id, smp), uv); }
vec4 mleTex2D(TexId id, u32 smp, vec2 uv, float mip) { return textureLod(mleSampler2D(id, smp), uv, mip); }
vec4 mleTex2D(TexId id, u32 smp, vec2 uv, vec2 dx, vec2 dy) { return textureGrad(mleSampler2D(id, smp), uv, dx, dy); }
vec4 mleTex2DArray(TexId id, u32 smp, vec3 uv_layer) { return texture(mleSampler2DArray(id, smp), uv_layer); }
vec4 mleTex2DArray(TexId id, u32 smp, vec3 uv_layer, float mip) { return textureLod(mleSampler2DArray(id, smp), uv_layer, mip); }
vec4 mleTex2DArray(TexId id, u32 smp, vec3 uv_layer, vec2 dx, vec2 dy) { return textureGrad(mleSampler2DArray(id, smp), uv_layer, dx, dy); }
vec4 mleTexCube(TexId id, u32 smp, vec3 dir) { return texture(mleSamplerCube(id, smp), dir); }
vec4 mleTexCube(TexId id, u32 smp, vec3 dir, float mip) { return textureLod(mleSamplerCube(id, smp), dir, mip); }

// How much light gets to something at this depth, from 0 to 1: 1 is near and 0 is far, and beyond the edge of the image nothing is in the way.
float mleShadow2D(TexId id, vec2 uv, float depth) { return textureLod(mleSampler2DShadow(id), vec3(uv, depth), 0); }
float mleShadow2DArray(TexId id, vec3 uv_layer, float depth) { return textureLod(mleSampler2DArrayShadow(id), vec4(uv_layer, depth), 0); }

// One pixel without a sampler. Beyond the edge of an image it is black, so only the first 8x8 pixels show that number 0 is not there.
vec4 mleFetch2D(TexId id, ivec2 pixel, int mip) { return texelFetch(mleTexture2D(id), pixel, id != 0 ? mip : 0); }
uvec4 mleFetch2DUint(TexId id, ivec2 pixel, int mip) { return texelFetch(mleUtexture2D(id), pixel, id != 0 ? mip : 0); }

// ---- Writing images ----
// These take the numbers of Image::img(). All pixels of a dispatch have to use the same ones. Writing beyond the edge of an image does nothing.

#ifdef GL_COMPUTE_SHADER
layout(set = 0, binding = 2) writeonly uniform image2D mle_images[];
layout(set = 0, binding = 2) writeonly uniform uimage2D mle_images_uint[];

void mleStore(ImgId id, ivec2 pixel, vec4 value) { imageStore(mle_images[id], pixel, value); }
void mleStore(ImgId id, ivec2 pixel, uvec4 value) { imageStore(mle_images_uint[id != 0 ? id : MLE_MISSING_IMG_UINT], pixel, value); }

// Some cards can only read when they know the format: mleLoad(RGBA16F, id, pixel). An image that a shader both reads and writes has to be used
// only like this, also for writing: imageStore(mleImage(RGBA16F, id), pixel, value), imageAtomicMax(mleImage(R32_UINT, id), pixel, value)
// For number 0 they give whatever somebody has written there.
#define mleImage(format, id) mle_image_##format[(id) != 0 ? (id) : mle_missing_##format]
#define mleLoad(format, id, pixel) imageLoad(mleImage(format, id), pixel)

#define MLE_FLOATS(name, format) \
    layout(set = 0, binding = 2, format) uniform image2D mle_image_##name[]; \
    const u32 mle_missing_##name = MLE_MISSING_IMG;
#define MLE_INTEGERS(name, format, missing) \
    layout(set = 0, binding = 2, format) uniform uimage2D mle_image_##name[]; \
    const u32 mle_missing_##name = missing;
MLE_FLOATS(R8, r8)
MLE_FLOATS(RG8, rg8)
MLE_FLOATS(RGBA8, rgba8)
MLE_FLOATS(A2B10G10R10, rgb10_a2)
MLE_FLOATS(R11G11B10F, r11f_g11f_b10f)
MLE_FLOATS(R16F, r16f)
MLE_FLOATS(RG16F, rg16f)
MLE_FLOATS(RGBA16F, rgba16f)
MLE_FLOATS(R32F, r32f)
MLE_FLOATS(RG32F, rg32f)
MLE_FLOATS(RGBA32F, rgba32f)
MLE_INTEGERS(R16_UINT, r16ui, MLE_MISSING_IMG_UINT4)
MLE_INTEGERS(RG16_UINT, rg16ui, MLE_MISSING_IMG_UINT4)
MLE_INTEGERS(RGBA16_UINT, rgba16ui, MLE_MISSING_IMG_UINT4)
MLE_INTEGERS(R32_UINT, r32ui, MLE_MISSING_IMG_UINT)
MLE_INTEGERS(RG32_UINT, rg32ui, MLE_MISSING_IMG_UINT4)
MLE_INTEGERS(RGBA32_UINT, rgba32ui, MLE_MISSING_IMG_UINT4)
#endif
#endif
