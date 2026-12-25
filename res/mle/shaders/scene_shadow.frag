#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/scene.glsl"

// Only for materials with holes

layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 color;

void main() {
    const MaterialData m = pc.materials.data[pc.material];
    if (baseColor(m, uv, color).a < m.cutoff) {
        discard;
        return;
    }
}
