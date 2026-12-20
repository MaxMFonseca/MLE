#ifndef MLE_SHADERS_CASCADES_H
#define MLE_SHADERS_CASCADES_H

// Radiance cascades: indirect light from the picture of the camera. All numbers of it, and what the CPU tells the shaders. How it works is in
// src/mle/lighting/CascadeMath.h.
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
#ifdef __cplusplus
namespace cascades {
#endif
const u32 MAX_LEVELS = 6;

// ---- Rays
const f32 RAMP = 0.15f;        // Half the width in which a cascade hands over to the next one, as a part of its reach
const f32 TAIL = 0.15f;        // Rays go on after that, because wide samples find some lights late.
const f32 EARLY = 0.5f;        // A cascade begins that many distances of its probes before the last one ends.
const f32 LONG_AFTER = 6;      // Steps are twice as long from here on,
const f32 LONGER_AFTER = 48;   // and twice as long again.
const f32 STEEPEST = 0.25f;    // Smallest cosine between a surface and the ray to the camera. Less is endlessly steep.
const f32 FLATTEST = 0.25f;    // Smallest cosine of the sun, when the light of a hidden side is guessed from the other one
const f32 LEVEL_VIEW = 0.05f;  // Sine of the angle under which the camera sees what is as high as itself, or higher
const f32 LIFT = 1;            // World units above the ground from which light from below is averaged
const f32 SAME_EDGE = 0.002f;  // Difference of two directions, as cotangents, that can come from rounding
const f32 TOUCH = 0.05f;       // World units between two surfaces that are still one thing

// ---- Solid things that go down to the ground on their hidden side
const u32 MOST_AWAY = 64;     // Texels to their far edge. Wider ones are solid down to the ground.
const f32 THIN_THICK = 0.3f;  // World units down to the lower side of things that don't, see OCCLUDER_THIN and OCCLUDER_NORMAL.
const f32 NORMAL_THICK = 0.4f;
const f32 EDGE_GAP = 0.15f;  // World units, besides what one step on a flat top is. A larger one is another thing.

// ---- Glowing air. Its picture has light, and place and size multiplied with the brightness (red + green + blue), so that averages are right.
const u32 AIR_MIPS = 5;
const f32 AIR_BRIGHTEST = 4000;  // Brighter air is as bright as this, otherwise its places and heights would be too large.
const f32 AIR_UNITS = 16;        // Heights are divided by this, places in the picture by the other one. So they fit into half floats.
const f32 AIR_TEXELS = 256;
const f32 TOP_LIGHT = 0.2f;  // Flat tops send their light up, and most of what gets light is beside them. This part of it counts there.
const f32 BORDER = 8;         // It fades out that far from the border of the picture. The rest comes from a list of lights.
const u32 MOST_OUTSIDE = 32;  // Lights in that list

// ---- Lights that a ray stores
const u32 SLOTS = 4;           // It can tell that many apart: below the horizontal, low, higher, and near.
const f32 LOW_LIGHT = 0.15f;   // Tangent of the angle above the horizontal where the slot of low lights ends
const f32 NEAR_LIGHT = 0.75f;  // Distances of the probes after the end of the last cascade where the slot of near lights ends
const f32 LIGHT_SIZE = 0.15f;  // Half of it in world units, when something hides a light

// ---- From probe to probe, and to the pixels
const f32 LEAST_WEIGHT = 0.063f;  // Of one of the four probes around a place. Those with less are left out.
const f32 WEIGHT_SLOPE = 30;      // They lose it slowly: it is multiplied with this times what is above the least one, up to 1.
const f32 IN_FRONT = 2;           // Probes in front of a surface lose weight, those behind it much more.
const f32 BEHIND = 8;
const f32 OFF_PLANE = 20;   // The same between a probe and a pixel, for each world unit
const f32 LONELY = 0.01f;   // A pixel reads 16 probes when its four have less weight together.
const f32 REMEMBERED = 0.15f;  // Seconds after which most of the light of the last pictures is gone, when somebody keeps them
const f32 SAME_DEPTH = 0.01f;  // Part of its distance that a place can be off, and still be the same one
const f32 UNSURE = 1.25f;      // So much brighter or darker than all probes around it, light from the last pictures can be. More has changed.
const f32 AROUND = 0.5f;    // So much of the way to the light of the probes around it can be off too. More flickers less, and less is quicker.
const f32 DARKEST = 0.15f;  // A pixel gets at least this part of the light that a surface like that of the probe gets.

// ---- Light for what floats over the surfaces
const i32 FLOATING_FAR = 9;        // It comes from probes up to that many texels away,
const f32 FLOATING_NEAR = 0.067f;  // and near ones count more: exp(-this * texels^2).

// ---- For the shaders
struct CascadeLevelData {  // See Level in CascadeMath.h.
    vec2i first;
    vec2i size;
    i32 spacing;
    u32 dirs;
    u32 group;
    u32 first_probe;  // In the buffer with those of all levels
    f32 reach;
    f32 begin;
    f32 known;
    f32 ramp_from;
    f32 ramp_to;
    f32 end;
    f32 near_until;
};
// A light, or the part of it, that is outside of the picture
struct CascadeOutsideData {
    vec3f center;
    f32 tall;  // Half its vertical size
    vec3f intensity;
    vec2f place;  // In the small pictures
};
struct CascadeData {
    vec3f eye;
    f32 near;
    vec3f right;
    vec3f up;
    vec3f forward;
    f32 focal;
    vec2f shake;     // See ViewData.
    vec2i extent;    // Of the pictures of the camera
    vec2i size;      // Of the small pictures
    vec2i air_size;  // Of the one with glowing air
    vec2i shift;     // See Layout.
    i32 texel;
    f32 texel_size;  // World units in the middle of the picture
    vec3f sun_dir;
    vec3f sky;
    vec3f far_ground;
    u32 levels;
    u32 outside_count;
    // Pictures of the camera
    TexId depth;
    TexId ground_depth;
    TexId camera_normal;
    TexId camera_emission;
    TexId camera_extra;
    TexId camera_source;
    // Small ones
    TexId solid;
    TexId source;
    TexId emission;
    TexId normal;
    TexId air;
    TexId air_shape;
    CascadeLevelData level[MAX_LEVELS];
    CascadeOutsideData outside[MOST_OUTSIDE];
};

struct CascadeProbeData {
    vec3f pos;
    f32 ground;    // World z of the ground below it. Stored heights begin there.
    vec2f normal;  // Of the surface without its small bumps, see packNormal().
};
MLE_PTR(CascadeProbePtr, CascadeProbeData)
struct CascadeStoredLight {
    u32 energy;  // Like R11G11B10F
    u32 at;      // In the small pictures, from the probe: two half floats, like the others
    u32 height;  // From the ground of the probe, and the spread. It is negative for glowing ground.
};
struct CascadeRayData {
    u32 ground;   // Radiance below the horizontal, like R11G11B10F
    u32 horizon;  // Height from the ground of the probe, and 1 / distance
    CascadeStoredLight cover;
    CascadeStoredLight lights[SLOTS];
};
MLE_PTR(CascadeRayPtr, CascadeRayData)

struct CascadeSurfacesPC {
    ImgId solid;
    ImgId source;
    ImgId emission;
    ImgId normal;
};
struct CascadeEdgesPC {
    ImgId solid;
};
// A ball of light without anything that is seen
struct CascadeGlowData {
    vec3f center;
    f32 half_width;
    vec3f intensity;
    f32 half_height;
};
MLE_PTR(CascadeGlowPtr, CascadeGlowData)
struct CascadeGlowPC {
    CascadeGlowPtr glows;
};
struct CascadeAirPC {
    TexId from;  // The mip before. For the first one what others have drawn, or 0 for nothing
    TexId from_shape;
    TexId glows;  // Only for the first one: the balls of light, or 0
    TexId glow_shapes;
    ImgId air;
    ImgId shape;
};
struct CascadeProbesPC {
    CascadeProbePtr probes;
};
struct CascadePC {
    CascadeProbePtr probes;
    CascadeRayPtr next;  // Of the level after this one
    CascadeRayPtr rays;
    u32 level;
    ImgId red;  // Three pictures for the light of the first level
    ImgId green;
    ImgId blue;
    ImgId whole;  // All that gets to these probes, no matter from where
    u32 pad;
};
struct CascadeLimitsPC {
    CascadeProbePtr probes;  // Of the first level
    TexId red;
    TexId green;
    TexId blue;
    ImgId less;
    ImgId more;
    u32 pad;
};
struct CascadeFloatingPC {
    CascadeProbePtr probes;  // Of the first level
    TexId red;
    TexId green;
    TexId blue;
    ImgId to_red;
    ImgId to_green;
    ImgId to_blue;
};
struct CascadePixelsPC {
    CascadeProbePtr probes;  // Of the first level
    vec2i corner;            // Of the visible part
    TexId red;
    TexId green;
    TexId blue;
    TexId whole;
    ImgId light;
    TexId last;  // The same image of the last picture, or 0. Where nothing is known, its alpha is 0.
    f32 part;    // How much of the light is new
    TexId less;  // Than the light of a probe, others around it have
    TexId more;
    u32 pad;
    mat4f last_view_proj;
};
#ifdef __cplusplus
}  // namespace cascades
#endif
MLE_SHARED_END
#endif
