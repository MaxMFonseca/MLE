#ifndef MLE_SHADERS_VIEW_H
#define MLE_SHADERS_VIEW_H

// What all shaders that draw a world know about its view. mle/gbuffer.glsl has it as `view`, and viewData() in GBuffer.h fills it.
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
// How a surface is in the way of indirect light. The camera only sees its upper side, so somebody has to say how far down it goes.
const u32 OCCLUDER_THIN = 0;    // Light passes below it: tree crowns.
const u32 OCCLUDER_NORMAL = 1;  // Things that float
const u32 OCCLUDER_SOLID = 2;   // Down to the ground: walls, enemies, and the ground itself
const u32 OCCLUDER_NONE = 3;    // Too loose to matter: grass

const u32 MAX_LAMPS = 256;
const u32 LAMP_TILE = 32;     // Pixels along each side of a tile
const f32 SHADOW_RADIUS = 3;  // Of the filter for the shadow of the sun, in pixels of its map

struct LampData {
    vec3f pos;
    f32 fade;     // 1 / reach^2
    vec3f color;  // Linear, with its power
    f32 size2;    // Closer than this, squared, the light does not get brighter.
};
MLE_PTR(LampPtr, LampData)
struct LampTile {
    u32 lamps[MAX_LAMPS / 32];  // One bit for each lamp that can reach something in the tile
};
MLE_PTR(LampTilePtr, LampTile)

// All light is measured in one unit: how bright a white card looks in it. So these are linear colors that can be compared with an emission.
struct LightData {
    vec3f sun_dir;      // To the sun, with length 1
    TexId shadow_map;   // 0: the sun throws no shadows.
    vec3f sun;          // On a card that faces it
    f32 shadow_offset;  // How far a place is moved along its normal, before the shadow map says whether it is in the shadow
    vec3f sky;
    u32 lamp_words;  // So many numbers of each tile can have bits.
    vec3f ground;
    u32 pad;
    mat4f shadow;  // From the world to the shadow map, like view_proj
    LampPtr lamps;
    LampTilePtr tiles;  // Row by row, for `size`
};

// See Fog in src/mle/lighting/Fog.h.
struct FogData {
    vec3f color;  // Linear
    f32 density;
    f32 height;
    f32 fade;
    f32 haze;
    f32 clear;
    vec2f edge_center;
    vec2f edge_size;
    f32 edge_radius;
    f32 edge_width;  // 0: there is no edge.
};

// Numbers of the images in GBuffer
struct GBufferIds {
    TexId albedo;
    TexId normal;
    TexId emission;
    TexId extra;
    TexId depth;
};

struct ViewData {
    mat4f view;           // From the world to the camera, which looks along -z there. x is on the right, and y goes up.
    mat4f view_proj;      // From the world to the picture. Depth is 1 at `near` and 0 far away.
    mat4f view_inv;       // And back
    mat4f view_proj_inv;  // See worldPos()
    vec3f eye;
    f32 near;
    vec2f size;     // Of all images, in pixels
    vec2f visible;  // Of the part that somebody sees. The rest is the guard band, for light from things that are just outside.
    f32 guard;      // Its width in pixels, on each side
    f32 focal;      // Something with the size 1 has so many pixels when it is 1 in front of the camera.
    f32 exposure;
    f32 time;            // In seconds
    GBufferIds gbuffer;  // Only in passes that read it
    u32 pad;
    LightData light;  // Only in passes that need it, see mle/light.glsl
    FogData fog;      // See mle/fog.glsl.
};
MLE_SHARED_END
#endif
