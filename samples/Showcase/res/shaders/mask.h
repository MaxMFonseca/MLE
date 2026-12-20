#ifndef SHOWCASE_MASK_H
#define SHOWCASE_MASK_H

// For src/ShowPass.cpp and mask.vert
#include "mle/shaders/model.h"

MLE_SHARED_BEGIN
struct MaskPC {
    mat4f to_picture;  // From the model
    PositionPtr positions;
    u32 outline;  // Which one, from 1 on
    u32 pad;
};
MLE_SHARED_END
#endif
