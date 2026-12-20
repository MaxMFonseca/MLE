#ifndef MLE_SHADERS_MATERIAL_H
#define MLE_SHADERS_MATERIAL_H

// What a surface looks like. All materials are in one array: Assets::materials() is its address, and Material::index() the place in there.
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
const u32 NO_PICTURE = 0xFFFFFFFF;  // Instead of the number of a picture. Then only the numbers of the material count.

// For MaterialData::flags
const u32 MATERIAL_PREMULTIPLIED = 1;  // The colors in the picture base_color_tex are multiplied with its alpha already.

// All colors are linear. A number and the picture for it are multiplied.
struct MaterialData {
    vec4f base_color;  // Times the color of the vertex, too
    vec3f emission;    // With its strength, so it may be above 1
    f32 metallic;
    f32 roughness;
    f32 normal_strength;     // For x and y of the normal
    f32 occlusion_strength;  // The light around it reaches mix(1.0, occlusion, occlusion_strength).
    f32 cutoff;              // Pixels with less alpha are not there. 0 when all of them are.
    TexId base_color_tex;
    TexId emission_tex;
    TexId normal_tex;  // Only x and y. z is sqrt(1 - x * x - y * y).
    TexId orm_tex;     // Red is occlusion, green is roughness and blue is metallic.
    u32 flags;
    u32 thing_color;  // Which one of SceneInstance::colors it is multiplied with, from 1 on, or 0 for none
    u32 pad[2];
    u32 surface[12];  // The parameters of a shader of the game, one after the other as in Surface::parameters, without gaps
};
MLE_PTR(MaterialsPtr, MaterialData)
MLE_SHARED_END
#endif
