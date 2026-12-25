#version 460
#extension GL_GOOGLE_include_directive : require
#define MLE_DRAWS_SURFACES
#include "mle/gbuffer.glsl"
#include "mle/shaders/scene.glsl"

layout(constant_id = 0) const bool HOLES = false;
layout(location = 0) in vec3 normal;
layout(location = 1) in vec4 tangent;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 color;
layout(location = 4) flat in uint occluder;

void main() {
    const MaterialData m = pc.materials.data[pc.material];
    const vec4 base = baseColor(m, uv, color);
    const vec3 orm = lookAt(m.orm_tex, uv).rgb;
    const vec3 emission = m.emission * lookAt(m.emission_tex, uv).rgb;
    vec2 bump = vec2(0);
    if (m.normal_tex != NO_PICTURE) {
        bump = mleTex2D(m.normal_tex, ANISO_REPEAT, uv).xy * 2 - 1;
    }
    if (HOLES && base.a < m.cutoff) {
        discard;
        return;
    }

    vec3 n = normalize(normal);
    if (bump != vec2(0)) {
        const vec3 t = normalize(tangent.xyz - n * dot(n, tangent.xyz));
        const vec3 b = cross(n, t) * tangent.w;
        const float up = sqrt(max(1 - dot(bump, bump), 0));
        n = normalize(mat3(t, b, n) * vec3(bump * m.normal_strength, up));
    }
    if (!gl_FrontFacing) {
        n = -n;
    }
    writeSurface(Surface(base.rgb, mix(1, orm.r, m.occlusion_strength), n, m.roughness * orm.g, emission, 1, m.metallic * orm.b, occluder));
}
