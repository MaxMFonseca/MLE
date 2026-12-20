#ifndef MLE_SHADERS_FOG_LIGHT_H
#define MLE_SHADERS_FOG_LIGHT_H

// For src/mle/lighting/FogLight.cpp and its shaders
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
// The cells of the world, in two levels: small ones around the middle of the picture, and large ones far around them. In the image, their layers lie next to
// each other from the lowest to the highest one, and the second level is below the first.
const u32 FOG_LEVELS = 2;
const u32 FOG_CELLS = 160;     // Along x and y
const u32 FOG_LAYERS = 20;     // Along z
const u32 FOG_LAYERS_ROW = 5;  // So many layers next to each other
const f32 FOG_CELL = 0.25;     // Size of the small ones. The large ones are four times as large.

// fog_cells.comp: rgb is the light in each cell, and alpha how dense the mist is there. 1 is the average.
struct FogCellsPC {
    vec3f origins[FOG_LEVELS];  // The corner of the first cell
    vec2f drift;                // So far the patches have moved.
    f32 time;
    ImgId dst;
};
// fog_volume.comp: rgb is the average light of the fog up to a slice, and alpha how dense the mist was on average.
struct FogVolumePC {
    vec3f origins[FOG_LEVELS];
    TexId cells;
    vec2u count;  // Of one slice
    vec2f scale;
    f32 near;
    f32 far;
    ImgId dst;
};
MLE_SHARED_END
#endif
