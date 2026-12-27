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
layout(location = 4) out vec3 world;
layout(location = 5) flat out uint occluder;
layout(location = 6) flat out float opacity;
layout(location = 7) flat out float glow;
layout(location = 8) flat out float moves;
layout(location = 9) out vec3 before;  // Where it was in the last picture
layout(location = 10) flat out uint flash;
out float gl_ClipDistance[1];
// The front of a see-through thing is drawn twice, and has to be at the same place.
invariant gl_Position;

// To the pose of the joints
void pose(inout vec4 x, inout vec4 y, inout vec4 z, SceneJointPtr joints) {
    const MeshSkin skin = pc.skin.data[gl_VertexIndex];
    const vec4 weights = unpackUnorm4x8(skin.weights);
    SceneJoint moved = SceneJoint(vec4(0), vec4(0), vec4(0));
    for (int i = 0; i < 4; ++i) {
        const SceneJoint joint = joints.data[(skin.joints >> (8 * i)) & 0xFF];
        moved.x += weights[i] * joint.x;
        moved.y += weights[i] * joint.y;
        moved.z += weights[i] * joint.z;
    }
    x = x.x * moved.x + x.y * moved.y + x.z * moved.z + vec4(0, 0, 0, x.w);
    y = y.x * moved.x + y.y * moved.y + y.z * moved.z + vec4(0, 0, 0, y.w);
    z = z.x * moved.x + z.y * moved.y + z.z * moved.z + vec4(0, 0, 0, z.w);
}

void main() {
    SceneInstance thing = pc.instances.data[gl_InstanceIndex];
    if (thing.has_joints != 0) {
        pose(thing.x, thing.y, thing.z, thing.joints);
    }
    const MeshAttributes look = pc.attributes.data[gl_VertexIndex];
    const vec4 pos = vec4(pc.positions.data[gl_VertexIndex], 1);
    world = vec3(dot(thing.x, pos), dot(thing.y, pos), dot(thing.z, pos));
    gl_Position = view.view_proj * vec4(world, 1);
    gl_ClipDistance[0] = world.z - view.lowest;
    before = world;
    if (thing.moves > 0) {
        if (thing.has_joints != 0) {
            pose(thing.last_x, thing.last_y, thing.last_z, thing.last_joints);
        }
        before = vec3(dot(thing.last_x, pos), dot(thing.last_y, pos), dot(thing.last_z, pos));
    }

    // A normal has to stay upright on its surface when the scale is not the same along all axes. In a mirror, all of these would point inside.
    const vec3 yz = cross(thing.y.xyz, thing.z.xyz);
    const vec3 n = unpackNormal(unpackSnorm2x16(look.normal)) * (dot(thing.x.xyz, yz) < 0 ? -1 : 1);
    normal = vec3(dot(yz, n), dot(cross(thing.z.xyz, thing.x.xyz), n), dot(cross(thing.x.xyz, thing.y.xyz), n));
    const vec3 t = unpackNormal(unpackSnorm2x16(look.tangent));
    tangent = vec4(dot(thing.x.xyz, t), dot(thing.y.xyz, t), dot(thing.z.xyz, t), (look.tangent & 0x10000u) != 0 ? -1 : 1);
    uv = look.uv;
    const vec4 srgb = unpackUnorm4x8(look.color);
    color = vec4(fromSrgb(srgb.rgb), srgb.a);
    const uint which = pc.materials.data[pc.material].thing_color;
    if (which != 0) {
        color.rgb *= fromSrgb(unpackUnorm4x8(thing.colors[which - 1]).rgb);
    }
    occluder = thing.occluder;
    opacity = thing.opacity;
    glow = thing.glow;
    moves = thing.moves;
    flash = thing.flash;
}
