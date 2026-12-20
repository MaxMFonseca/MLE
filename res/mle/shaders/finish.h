#ifndef MLE_SHADERS_FINISH_H
#define MLE_SHADERS_FINISH_H

// For src/mle/finish/Finish.cpp and its shaders
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
// steady.comp
struct SteadyPC {
    TexId lit;
    TexId last;  // The last picture, squeezed, and 1 / depth, or 0 where nothing stood
    ImgId now;   // The same for the next one
    ImgId dst;
    f32 part;    // How much of the picture is new
    u32 pad;
};
// taa.comp
struct TaaPC {
    TexId lit;
    TexId last;  // What `now` was in the last picture, squeezed
    ImgId now;
    ImgId dst;
    f32 part;  // How much of the picture is new. 1: there is no last one.
};
// mips_down.comp: half the size, and smoother
struct MipsDownPC {
    TexId src;
    ImgId dst;
    f32 limit;     // Brighter pixels count as if they had this much. 0: they are fine already.
    f32 exposure;  // All of it is multiplied with this.
};
// mips_up.comp
struct MipsUpPC {
    TexId small;
    ImgId dst;  // Twice as large. It keeps 1 - share of what it has.
    f32 share;  // Of the small one
};

const u32 GRADING_STEPS = 32;  // Of the table with all colors, for each channel. In the image the ones for blue are next to each other.
// grading.comp
struct GradingPC {
    vec3f white;  // What becomes of white
    f32 contrast;
    vec3f shadows;
    f32 saturation;
    vec3f lights;
    ImgId dst;
};
// develop.frag
struct DevelopPC {
    vec2i corner;  // Of the visible part in the image with the light
    vec2f size;    // Of the visible part
    TexId lit;
    TexId bloom;  // 0: none
    TexId table;  // 0: none
    f32 exposure;
    f32 bloom_share;
    f32 bloom_limit;
    f32 vignette;
};

// Everything about the lines around things
const u32 OUTLINE_NUMBERS = 127;  // A pixel of the mask has one of these, or 0 for nothing.
const u32 OUTLINE_HIDDEN = 128;   // And this bit when something is in front of the thing.
struct OutlineData {
    vec4f line;    // Linear, with its alpha
    vec4f hidden;  // The same
};
MLE_PTR(OutlinePtr, OutlineData)
// outline_near.comp: which is the highest number on the left and on the right, and how far away?
struct OutlineNearPC {
    OutlinePtr outlines;
    u32 count;
    i32 reach;
    TexId mask;
    ImgId dst;
};
// outline.frag
struct OutlinePC {
    OutlinePtr outlines;
    vec2i corner;  // Of the picture in the mask
    u32 count;
    i32 reach;
    TexId mask;
    TexId near;
    f32 width;
    u32 pad;
};

// edges.comp: where neighbours are different
struct EdgesPC {
    TexId picture;
    ImgId dst;
};
// edge_shares.comp: how far a smooth line instead of the steps would get into the pixels at both sides of an edge
struct EdgeSharesPC {
    TexId edges;
    ImgId dst;
};
// antialias.frag
struct AntialiasPC {
    TexId picture;
    TexId shares;
};

// upscale.frag
struct UpscalePC {
    vec2f step;  // From one pixel of the result to the next one, in pixels of the picture
    TexId picture;
};
// sharpen.frag
struct SharpenPC {
    TexId picture;
    f32 amount;
};

// blur.frag
struct BlurPC {
    TexId picture;
    TexId small;
    f32 share;  // Of the small one
};
MLE_SHARED_END
#endif
