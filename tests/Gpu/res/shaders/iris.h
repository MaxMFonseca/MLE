#ifndef SHADERS_IRIS_H
#define SHADERS_IRIS_H

// A step of a game in the middle of Finish
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct IrisPC {
    vec2f center;
    f32 radius;
};
MLE_SHARED_END
#endif
