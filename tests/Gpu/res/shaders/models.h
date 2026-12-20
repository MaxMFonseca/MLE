#ifndef MODELS_H
#define MODELS_H

// What the tests of models and their shaders share.
#include "mle/shaders/material.h"
#include "mle/shaders/model.h"
#include "shaders/test.h"

MLE_SHARED_BEGIN
// model.vert, for color.frag
struct DrawModelPC {
    mat4f to_screen;
    PositionPtr positions;
    AttributesPtr attributes;
};

// material.comp: what a shader finds in a material
struct SeenMaterial {
    vec4f color;  // The middle of the picture times the factor. The picture is white when there is none.
    vec3f emission;
    f32 metallic;
    f32 roughness;
    f32 normal_strength;
    f32 occlusion_strength;
    f32 cutoff;
    vec4f picture;  // The middle of the one whose number is the first parameter of the surface
    vec4f values;   // The parameters from the second one on
    u32 flags;
    u32 pad[3];
};
MLE_PTR(SeenPtr, SeenMaterial)
struct MaterialPC {
    MaterialsPtr materials;
    SeenPtr seen;
    u32 index;
    u32 pad;
};
MLE_SHARED_END
#endif
