#ifndef SHAPES_H
#define SHAPES_H

// A world of boxes and balls, for pictures without models and materials.
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct Shape {
    mat3f axes;  // Its own axes in the world
    vec3f center;
    vec3f size;  // Half of it, along its own axes
    u32 ball;    // 1: it has no corners.
    u32 occluder;
    // What it looks like, see Surface in mle/gbuffer.glsl
    vec3f albedo;
    f32 occlusion;
    vec3f emission;
    f32 glow;
    f32 roughness;
    f32 metal;
};
MLE_PTR(ShapePtr, Shape)

struct ShapesPC {
    ShapePtr shapes;
    u32 count;
    u32 number;  // Of their outline, for shapes_outline.frag
};

// read_surfaces.comp: what somebody finds in the images of GBuffer
struct SurfaceResult {
    vec3f pos;
    vec3f normal;
    vec3f albedo;
    f32 occlusion;
    vec3f emission;
    f32 glow;
    f32 roughness;
    f32 metal;
    u32 occluder;
};
MLE_PTR(SurfaceResultPtr, SurfaceResult)
struct SurfacesPC {
    SurfaceResultPtr results;  // One for each pixel
};

// light_probe.comp: what mle/light.glsl says about one place
struct LightProbe {
    vec3f pos;
    vec3f normal;
    vec3f to_eye;
    vec3f to_light;
    vec3f albedo;
    f32 roughness;
    f32 metal;
    f32 occlusion;
};
MLE_PTR(LightProbePtr, LightProbe)
struct LightProbeResult {
    vec3f one_light;  // From to_light, with the power 1
    vec3f direct;     // From sun and lamps
    vec3f ambient;
    vec3f fluence;
    vec3f normal;  // After its way through the images of GBuffer, but with all of its digits
    f32 shadow;    // How much of the sun gets there
};
MLE_PTR(LightProbeResultPtr, LightProbeResult)
struct LightProbePC {
    LightProbePtr probes;
    LightProbeResultPtr results;
    u32 count;
    u32 pad;
};
MLE_SHARED_END
#endif
