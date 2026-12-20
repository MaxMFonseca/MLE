#ifndef MLE_SHADERS_SHARED_H
#define MLE_SHADERS_SHARED_H

// Structs that C++ and shaders share are written once, in a header that both include. In C++ they are in the namespace mle.
//
//   #include "mle/shaders/shared.h"
//
//   MLE_SHARED_BEGIN
//   struct Particle {
//       vec3f pos;
//       u32 color;
//   };
//   MLE_PTR(ParticlePtr, Particle)
//
//   struct ParticlesPC {
//       ParticlePtr particles;  // C++: Buffer::address(). GLSL: pc.particles.data[i].pos
//       TexId texture;
//       f32 size;
//   };
//   MLE_SHARED_END
//
// In them work u32 i32 f32, vec2f vec2i vec2u and the same with 3 and 4, mat3f mat4f, TexId ImgId, and arrays and structs of these. u8 and u16
// too, but not in push constants: most AMD drivers for Windows cannot do that. No bool, because it has another size in GLSL.
//
// Other shaders change while the program runs, but one with a changed .h file waits until the program is built again. So what C++ does not
// need belongs into a .glsl file.

#ifdef __cplusplus
#include "mle/gpu/Types.h"

// C++ fills up the end of a struct that has an address in it, and GLSL does not. Then whatever comes after such a struct is in another place.
// So padding is an error here: write it down as a u32.
#define MLE_SHARED_BEGIN _Pragma("clang diagnostic push") _Pragma("clang diagnostic error \"-Wpadded\"") namespace mle {
#define MLE_SHARED_END \
    }                  \
    _Pragma("clang diagnostic pop")

// The type of an address where one or more of these structs are. It is a multiple of 16, like those of Buffer::address() and GpuFrame::alloc().
#define MLE_PTR(name, type) using name = GpuPtr<type>;

#else
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_8bit_storage : require
#extension GL_EXT_shader_16bit_storage : require

#define MLE_SHARED_BEGIN
#define MLE_SHARED_END
#define MLE_PTR(name, type)                                                     \
    layout(buffer_reference, scalar, buffer_reference_align = 16) buffer name { \
        type data[];                                                            \
    };

#define u8 uint8_t
#define u16 uint16_t
#define u32 uint
#define i32 int
#define f32 float
#define vec2f vec2
#define vec3f vec3
#define vec4f vec4
#define vec2i ivec2
#define vec3i ivec3
#define vec4i ivec4
#define vec2u uvec2
#define vec3u uvec3
#define vec4u uvec4
#define mat3f mat3
#define mat4f mat4
#define TexId uint
#define ImgId uint
#endif

MLE_SHARED_BEGIN
// Samplers: what a shader reads between the pixels of an image, and beyond its edge.
const u32 LINEAR_CLAMP = 0;
const u32 LINEAR_REPEAT = 1;
const u32 LINEAR_MIRROR = 2;
const u32 NEAREST_CLAMP = 3;
const u32 NEAREST_REPEAT = 4;
const u32 ANISO_REPEAT = 5;  // Like LINEAR_REPEAT, and still sharp on ground that is seen from the side
const u32 LINEAR_BLACK = 6;  // Beyond the edge there is nothing.

// The rest is only for heap.glsl and Heap.cpp.
const u32 MLE_SHADOW = 7;
const u32 MLE_SAMPLERS = 8;
// Pictures for number 0, one for each way to read an image
const u32 MLE_MISSING = 0;
const u32 MLE_MISSING_ARRAY = 1;
const u32 MLE_MISSING_CUBE = 2;
const u32 MLE_MISSING_UINT = 3;
const u32 MLE_MISSING_DEPTH = 4;
const u32 MLE_MISSING_DEPTH_ARRAY = 5;
// And for each way to write one
const u32 MLE_MISSING_IMG = 0;
const u32 MLE_MISSING_IMG_UINT = 1;   // R32_UINT, for atomics
const u32 MLE_MISSING_IMG_UINT4 = 2;  // All other integers
MLE_SHARED_END
#endif
