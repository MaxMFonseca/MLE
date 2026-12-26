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
    SceneInstance thing = pc.instances.data[gl_InstanceIndex];
    if (thing.has_joints != 0) {
        const MeshSkin skin = pc.skin.data[gl_VertexIndex];
        const vec4 weights = unpackUnorm4x8(skin.weights);
        SceneJoint moved = SceneJoint(vec4(0), vec4(0), vec4(0));
        for (int i = 0; i < 4; ++i) {
            const SceneJoint joint = thing.joints.data[(skin.joints >> (8 * i)) & 0xFF];
            moved.x += weights[i] * joint.x;
            moved.y += weights[i] * joint.y;
            moved.z += weights[i] * joint.z;
        }
        thing.x = thing.x.x * moved.x + thing.x.y * moved.y + thing.x.z * moved.z + vec4(0, 0, 0, thing.x.w);
        thing.y = thing.y.x * moved.x + thing.y.y * moved.y + thing.y.z * moved.z + vec4(0, 0, 0, thing.y.w);
        thing.z = thing.z.x * moved.x + thing.z.y * moved.y + thing.z.z * moved.z + vec4(0, 0, 0, thing.z.w);
    }
    const MeshAttributes look = pc.attributes.data[gl_VertexIndex];
    const vec4 pos = vec4(pc.positions.data[gl_VertexIndex], 1);
    gl_Position = view.view_proj * vec4(dot(thing.x, pos), dot(thing.y, pos), dot(thing.z, pos), 1);

    // A normal has to stay upright on its surface when the scale is not the same along all axes. In a mirror, all of these would point inside.
    const vec3 yz = cross(thing.y.xyz, thing.z.xyz);
    const vec3 n = unpackNormal(unpackSnorm2x16(look.normal)) * (dot(thing.x.xyz, yz) < 0 ? -1 : 1);
    normal = vec3(dot(yz, n), dot(cross(thing.z.xyz, thing.x.xyz), n), dot(cross(thing.x.xyz, thing.y.xyz), n));
    const vec3 t = unpackNormal(unpackSnorm2x16(look.tangent));
    tangent = vec4(dot(thing.x.xyz, t), dot(thing.y.xyz, t), dot(thing.z.xyz, t), (look.tangent & 0x10000u) != 0 ? -1 : 1);
    uv = look.uv;
    const vec4 srgb = unpackUnorm4x8(look.color);
    color = vec4(fromSrgb(srgb.rgb), srgb.a);
    occluder = thing.occluder;
}
