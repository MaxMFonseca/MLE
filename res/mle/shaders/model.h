#ifndef MLE_SHADERS_MODEL_H
#define MLE_SHADERS_MODEL_H

// What is in the memory of the card for models, as the cooker has made it, see mle/cook/File.h. The addresses come from Model::geometry().
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct MeshAttributes {
    u32 normal;   // Two numbers for unpackSnorm2x16(). cook::unpackDirection() says how a direction comes out of them.
    u32 tangent;  // The same. The bitangent is cross(normal, tangent), turned around when bit 16 is set.
    vec2f uv;
    u32 color;  // For unpackUnorm4x8(). Gamma-encoded (sRGB), alpha is not
};
struct MeshSkin {
    u32 joints;   // Four of them, 8 bits each, the first one in the lowest bits
    u32 weights;  // For unpackUnorm4x8(). Their sum is 1.
};
MLE_PTR(PositionPtr, vec3f)
MLE_PTR(AttributesPtr, MeshAttributes)
MLE_PTR(SkinPtr, MeshSkin)
MLE_SHARED_END
#endif
