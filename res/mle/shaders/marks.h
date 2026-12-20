#ifndef MLE_SHADERS_MARKS_H
#define MLE_SHADERS_MARKS_H

// mark.vert, mark_paint.frag and mark_warning.frag
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
// Like GroundMark::Shape
const u32 MARK_CIRCLE = 0;
const u32 MARK_RING = 1;
const u32 MARK_SECTOR = 2;
const u32 MARK_BOX = 3;
const u32 MARK_PICTURE = 4;

struct MarkData {
    vec4f color;  // Linear
    vec2f pos;
    vec2f front;  // The direction in which it looks
    vec2f size;
    vec2f edge;  // Of a sector: sine and cosine of half its angle
    f32 z;
    f32 fill;
    u32 shape;
    TexId picture;
    u32 is_premultiplied;  // The picture
};
MLE_PTR(MarkPtr, MarkData)

struct MarksPC {
    MarkPtr marks;
    TexId depth;         // Of the nearest surfaces, for warnings
    TexId ground_depth;  // Only of the ground
};
MLE_SHARED_END
#endif
