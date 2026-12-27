#ifndef MLE_SHADERS_SCENE_H
#define MLE_SHADERS_SCENE_H

// For src/mle/scene/Scene.cpp and its shaders
#include "mle/shaders/material.h"
#include "mle/shaders/model.h"

MLE_SHARED_BEGIN
// What a surface is drawn for, see mle/surface.glsl
const u32 SURFACE_SOLID = 0;  // The images of GBuffer
const u32 SURFACE_CLEAR = 1;  // The picture itself, over what is behind it
const u32 SURFACE_DEPTH = 2;  // Shadows, and the front of a see-through thing

// Like cook::MaterialInfo::Alpha
const u32 ALPHA_OPAQUE = 0;
const u32 ALPHA_MASK = 1;
const u32 ALPHA_BLEND = 2;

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
    u32 colors[4];  // For MaterialData::thing_color. 8 bits for each channel, sRGB
    f32 opacity;
    f32 glow;      // See Surface in mle/gbuffer.glsl. It is multiplied with this.
    f32 moves;     // 1: it was not in this place in the last picture.
    u32 flash;     // The color it turns into, like `colors`, and in its alpha how far
    vec4f last_x;  // Where it was then
    vec4f last_y;
    vec4f last_z;
    SceneJointPtr last_joints;
};
MLE_PTR(SceneInstancePtr, SceneInstance)

// scene.vert and mle/surface.glsl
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
