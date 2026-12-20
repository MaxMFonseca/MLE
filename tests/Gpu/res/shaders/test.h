#ifndef TEST_H
#define TEST_H

// What the tests and their shaders share.
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
MLE_PTR(U32Ptr, u32)
MLE_PTR(ColorPtr, vec4f)

// probe.comp: reads one image after the other, each in its own way
const u32 READ_2D = 0;
const u32 READ_2D_MIP = 1;
const u32 READ_2D_ARRAY = 2;
const u32 READ_CUBE = 3;
const u32 READ_SHADOW = 4;
const u32 READ_SHADOW_ARRAY = 5;
const u32 READ_PIXEL = 6;
const u32 READ_PIXEL_UINT = 7;
const u32 READ_GATHER = 8;
const u32 READ_2D_CHANGE = 9;
const u32 READ_2D_ARRAY_CHANGE = 10;
struct Probe {
    TexId image;
    u32 how;  // READ_
    u32 smp;
    f32 mip;  // For _CHANGE, how far apart two pixels are
    vec4f at;
};
MLE_PTR(ProbePtr, Probe)
struct ProbePC {
    ProbePtr probes;
    ColorPtr results;
    u32 first;
    u32 count;
};

// everything.comp: all that a shader can get, in one
struct Weather {
    mat4f turn;
    vec3f wind;
    u16 speed;  // These sizes work here, but not in push constants.
    u8 slower;
    u8 pad;
};
struct EverythingPC {
    U32Ptr numbers;
    U32Ptr sums;
    TexId from;
    ImgId to;
};

// half.comp: makes a mip from the one before it
struct HalfPC {
    TexId from;
    ImgId to;
    vec2f size;
};

// types.comp: every type that both sides can use
struct Inner {
    vec3f a;
    u32 b;
};
struct Every {
    u8 u8s[3];
    u8 one_u8;
    u16 a_u16;
    u16 b_u16;
    u32 a_u32;
    i32 a_i32;
    f32 a_f32;
    vec2f a_vec2f;
    vec3f a_vec3f;
    vec4f a_vec4f;
    vec2i a_vec2i;
    vec3i a_vec3i;
    vec4i a_vec4i;
    vec2u a_vec2u;
    vec3u a_vec3u;
    vec4u a_vec4u;
    mat3f a_mat3f;
    mat4f a_mat4f;
    TexId a_tex;
    ImgId an_img;
    Inner inner[2];
    f32 floats[3];
    U32Ptr an_address;
    u32 last;
    u32 pad;
};
MLE_PTR(EveryPtr, Every)
struct EveryPC {
    EveryPtr all;
    ColorPtr values;
};

// corners.vert. color.frag draws the color, and image.frag takes it for the place, the number and the sampler of an image.
struct Corner {
    vec2f pos;
    f32 depth;
    vec4f color;
};
MLE_PTR(CornerPtr, Corner)
struct CornersPC {
    CornerPtr corners;
};

// formats.comp
const u32 WRITE_FLOATS = 0;
const u32 WRITE_INTEGERS = 1;
const u32 READ_BACK = 2;
const u32 ADD_ONE = 3;
const u32 WRITE_LARGE = 4;  // The largest pixels that there are
struct FormatsPC {
    ColorPtr seen;
    ImgId image;
    u32 format;
    u32 todo;
    u32 pad;
};

// constants.comp
struct ConstantsPC {
    ColorPtr values;
    U32Ptr groups;
};
MLE_SHARED_END
#endif
