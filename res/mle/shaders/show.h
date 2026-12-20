#ifndef MLE_SHADERS_SHOW_H
#define MLE_SHADERS_SHOW_H

#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct ShowPC {
    vec2f corner;  // Of the window, in pixels of the image
    f32 step;      // From one pixel of the window to the next one, in pixels of the image
    f32 scale;
    u32 integers;  // 1: the image has whole numbers.
    u32 grey;      // 1: it has only one channel.
    TexId src;
    ImgId dst;
};
MLE_SHARED_END
#endif
