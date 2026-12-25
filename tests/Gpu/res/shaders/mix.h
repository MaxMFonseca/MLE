#ifndef MIX_H
#define MIX_H

// For graphs of random passes. A value goes from 0 to 255, and a pixel has it as the bits of a float below 1, which every format can store.
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
MLE_PTR(PixelPtr, u32)

// Where pixels are
const u32 MIX_BUFFER = 0;
const u32 MIX_RGBA8 = 1;  // Their bits are in four channels.
const u32 MIX_UINT = 2;
const u32 MIX_FLOAT = 3;

struct MixFrom {
    PixelPtr pixels;
    TexId image;
    u32 kind;
    u32 array;  // 1: the number is for an array.
    u32 layer;  // Of the array
    u32 mip;    // Of what the number is for
    u32 pad;
    vec2u size;
};
struct MixTo {
    PixelPtr pixels;
    ImgId image;
    u32 kind;
    u32 adds;  // 1: to the value that is there
    u32 pad;
    vec2u offset;  // Only this rectangle gets new values.
    vec2u extent;
};
// The new value of a pixel depends on its place and on everything in `from`.
struct Mix {
    MixFrom from[3];
    MixTo to[3];
    u32 froms;
    u32 tos;
    u32 add;
    u32 pad;
};
MLE_PTR(MixPtr, Mix)
struct MixPC {
    MixPtr mix;
    vec2f size;  // Of the target. The rest is for mix.vert too.
    f32 depth;
    u32 pad;
};

// numbers.comp: copies numbers for indirect draws and dispatches
struct NumbersPC {
    PixelPtr from;
    PixelPtr to;
    u32 count;
    u32 pad;
};
MLE_SHARED_END
#endif
