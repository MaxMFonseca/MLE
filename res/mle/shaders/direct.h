#ifndef MLE_SHADERS_DIRECT_H
#define MLE_SHADERS_DIRECT_H

#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct DirectLightPC {
    ImgId lit;
    ImgId source;  // 0 when nobody wants it
    u32 ambient;   // 0: somebody else adds the light from all around.
};
MLE_SHARED_END
#endif
