#ifndef MLE_SHADERS_DIRECT_H
#define MLE_SHADERS_DIRECT_H

#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct DirectLightPC {
    ImgId lit;
    ImgId source;  // 0 when nobody wants it
};
MLE_SHARED_END
#endif
