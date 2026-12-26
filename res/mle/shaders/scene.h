#ifndef MLE_SHADERS_SCENE_H
#define MLE_SHADERS_SCENE_H

// For src/mle/scene/Scene.cpp and its shaders
#include "mle/shaders/material.h"
#include "mle/shaders/model.h"

MLE_SHARED_BEGIN
// The rows of the matrix from a vertex of a model to its place there, for one joint
struct SceneJoint {
    vec4f x;
    vec4f y;
    vec4f z;
};
MLE_PTR(SceneJointPtr, SceneJoint)
struct SceneInstance {
    vec4f x;  // The rows of the matrix from the model to the world. The fourth one is 0, 0, 0, 1.
    vec4f y;
    vec4f z;
    u32 occluder;
    u32 has_joints;
    SceneJointPtr joints;
};
MLE_PTR(SceneInstancePtr, SceneInstance)

// scene.vert, scene.frag and scene_shadow.frag
struct ScenePC {
    SceneInstancePtr instances;
    PositionPtr positions;
    AttributesPtr attributes;
    SkinPtr skin;
    MaterialsPtr materials;
    u32 material;
    u32 pad;
};

// indirect.frag
struct IndirectPC {
    TexId light;  // Of RadianceCascades. 0: it is the same everywhere.
};

// picture.frag
struct PicturePC {
    TexId picture;
};
MLE_SHARED_END
#endif
