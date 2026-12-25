#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/color.glsl"
#include "mle/shaders/normal.glsl"
#include "mle/shaders/scene.glsl"
#include "mle/shaders/view.h"

MLE_VIEW(ViewData, view)
layout(location = 0) out vec3 normal;
layout(location = 1) out vec4 tangent;  // w: 1, or -1 when the bitangent is turned around
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 color;
layout(location = 4) flat out uint occluder;

void main() {
    const SceneInstance thing = pc.instances.data[gl_InstanceIndex];
    const MeshAttributes look = pc.attributes.data[gl_VertexIndex];
    const vec4 pos = vec4(pc.positions.data[gl_VertexIndex], 1);
    gl_Position = view.view_proj * vec4(dot(thing.x, pos), dot(thing.y, pos), dot(thing.z, pos), 1);

    // A normal has to stay upright on its surface when the scale is not the same along all axes.
    const vec3 n = unpackNormal(unpackSnorm2x16(look.normal));
    normal = vec3(dot(cross(thing.y.xyz, thing.z.xyz), n), dot(cross(thing.z.xyz, thing.x.xyz), n), dot(cross(thing.x.xyz, thing.y.xyz), n));
    const vec3 t = unpackNormal(unpackSnorm2x16(look.tangent));
    tangent = vec4(dot(thing.x.xyz, t), dot(thing.y.xyz, t), dot(thing.z.xyz, t), (look.tangent & 0x10000u) != 0 ? -1 : 1);
    uv = look.uv;
    const vec4 srgb = unpackUnorm4x8(look.color);
    color = vec4(fromSrgb(srgb.rgb), srgb.a);
    occluder = thing.occluder;
}
