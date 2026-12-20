#ifndef MLE_SHADERS_UI_H
#define MLE_SHADERS_UI_H

#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
// What a quad is
const u32 UI_BOX = 0;      // Four colors, one for each corner, and a border over them
const u32 UI_PICTURE = 1;  // In the first color
const u32 UI_SHADOW = 2;   // Around a box
const u32 UI_LETTER = 3;   // Or something else from the distance fields
const u32 UI_LINE = 4;     // With round ends, through the points (uv.xy, uv.zw), or a curve that also has two points in `colors`, as the bits of floats

// How much the number in a distance field changes from one of its pixels to the next, see ui::Fonts::field().
const u32 UI_FIELD_STEPS = 14;

// Lengths are pixels, a box is its upper left and its lower right corner, and a color is R, G, B, A in memory: the sRGB numbers of a table.
struct UiQuad {
    vec4f rect;    // What it covers. A shadow is larger by `soft`.
    vec4f shape;   // The box with the round corners that it is in. `filled` is a part of that too.
    vec4f uv;      // The part of the picture, or of the distance fields
    vec4u colors;  // Upper left, upper right, lower left, lower right
    u32 border_color;  // And that of a line
    f32 border;  // Of a letter: so much wider it is, for an outline below another one.
    f32 radius;
    f32 soft;  // Of a shadow and a line: how wide it is. Of a letter: how large a pixel of its distance field is.
    f32 filled;
    f32 opacity;
    u32 filled_from;  // ui::Side. Of a line: how many straight pieces it has, 1: no curve.
    u32 kind;
    u32 clip;     // Its number, 0: nothing cuts it off.
    u32 picture;  // On the main thread a place in ui::Frame::pictures, for the shader a TexId
    u32 place;    // 0: on the screen. Otherwise it is so much moved as this one of UiPC::places says.
};
MLE_PTR(UiQuadPtr, UiQuad)

struct UiClip {
    vec4f shape;
    vec4f seen;  // What other areas around it leave
    f32 radius;
};
MLE_PTR(UiClipPtr, UiClip)

struct UiShift {
    vec2f pixels;
};
MLE_PTR(UiShiftPtr, UiShift)

struct UiPC {
    UiQuadPtr quads;
    UiClipPtr clips;
    UiShiftPtr places;
    vec2f size;  // Of the whole UI
    TexId letters;
    u32 pad;
};
MLE_SHARED_END
#endif
