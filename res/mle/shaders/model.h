#ifndef MLE_SHADERS_MODEL_H
#define MLE_SHADERS_MODEL_H

// What is in the memory of the card for models and clips, as the cooker has made it, see mle/cook/File.h. The addresses come from
// Model::geometry() and Clip::tracks(), see mle/assets.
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
// The matrix that moves a vertex is the pose of its joint, times those of all its parents before it, times inverse_bind.
struct SkeletonJoint {
    vec4f inverse_bind_x;  // The rows of a matrix. The fourth one is 0, 0, 0, 1.
    vec4f inverse_bind_y;
    vec4f inverse_bind_z;
    vec4f rest_rotation;  // Without a clip: relative to the parent, x y z w
    vec3f rest_position;
    u32 parent;  // It comes before this one. The first joint has none, and 0xFFFFFFFF here.
    vec3f rest_scale;
    u32 pad;
};
// Position, rotation and scale of joint 0, then of joint 1 and so on. The value is offset + scale * sample.
struct ClipTrack {
    vec4f offset;
    vec4f scale;
    u32 column;  // The sample is samples[frame * columns + column]. 0xFFFFFFFF when it never changes: then it is offset.
};
// Two numbers in each, for unpackUnorm2x16()
struct ClipSample {
    u32 xy;
    u32 zw;
};
MLE_PTR(PositionPtr, vec3f)
MLE_PTR(AttributesPtr, MeshAttributes)
MLE_PTR(SkinPtr, MeshSkin)
MLE_PTR(JointPtr, SkeletonJoint)
MLE_PTR(TrackPtr, ClipTrack)
MLE_PTR(SamplePtr, ClipSample)
MLE_SHARED_END
#endif
