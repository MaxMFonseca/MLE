#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/fog.glsl"
#include "mle/shaders/particles.h"

// A small picture for each particle. Light and fog are the same for all of it.

MLE_PUSH(ParticlesPC, pc)
layout(location = 0) out vec2 place;  // -1 to 1
layout(location = 1) flat out uint number;
layout(location = 2) flat out vec4 color;  // Times alpha already
layout(location = 3) flat out float cover;

void main() {
    number = gl_InstanceIndex;
    const ParticleData one = pc.particles.data[number];
    const uint corner = uint[](0, 1, 2, 2, 1, 3)[gl_VertexIndex];
    place = vec2((corner & 1) != 0 ? 1 : -1, (corner & 2) != 0 ? 1 : -1);
    const vec4 middle = view.view_proj * vec4(one.pos, 1);
    const vec2 uv = aroundPlace(clamp(middle.xy / max(middle.w, 1e-3) * 0.5 + 0.5, 0, 1), one.pos);
    const vec3 light = one.lit > 0 ? mix(vec3(1), lightInAir(uv, one.pos), one.lit) : vec3(1);
    const vec4 fog = fogAt(uv, one.pos);
    color = vec4(cleanLight(one.color.rgb * light * (1 - fog.a) + fog.rgb * one.cover), 1) * one.color.a;
    cover = one.cover;
    gl_Position = view.view_proj * vec4(one.pos + one.right * place.x + one.up * place.y, 1);
}
