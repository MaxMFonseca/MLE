#ifndef MLE_SURFACE_GLSL
#define MLE_SURFACE_GLSL

// For surfaces of a game. mle/materials/standard.lua says how a material gets one. The whole shader is one function, and Scene does the rest: light,
// shadows, holes, fog, and what is behind it.
//
//   #version 460
//   #extension GL_GOOGLE_include_directive : require
//   #include "mle/surface.glsl"
//
//   void surface(SurfaceInput i, inout Surface s, inout float alpha) {
//       const float wave = 0.5 + 0.5 * sin(view.time * 3 + i.pos.x);
//       s.emission += parameterVec3(0) * wave;
//       alpha *= parameterPicture(3, i.uv + vec2(view.time * 0.1, 0)).r;
//   }
//
// s and alpha are what the standard surface makes of the material. The number of a parameter is its place in the alphabetical order of their names, where a
// vec2 takes two places, a vec3 three, and a vec4 or a color four.

#define MLE_DRAWS_SURFACES
#include "mle/fog.glsl"
#include "mle/shaders/scene.glsl"

struct SurfaceInput {
    vec3 pos;     // In the world
    vec2 uv;
    vec4 color;   // Of the vertex, and linear
    vec3 normal;  // Without the normal map. It looks to the eye.
};

void surface(SurfaceInput i, inout Surface s, inout float alpha);

float parameter(uint place) { return uintBitsToFloat(pc.materials.data[pc.material].surface[place]); }
vec2 parameterVec2(uint place) { return vec2(parameter(place), parameter(place + 1)); }
vec3 parameterVec3(uint place) { return vec3(parameterVec2(place), parameter(place + 2)); }
vec4 parameterVec4(uint place) { return vec4(parameterVec3(place), parameter(place + 3)); }  // Colors too. They are linear.
vec4 parameterPicture(uint place, vec2 uv) { return lookAt(pc.materials.data[pc.material].surface[place], uv); }

// What flat water shows of the world above it, see Mirror in src/mle/scene/Scene.h: its light, and from 0 to 1 how much is there. `normal` is that of the
// waves. Only for materials with alpha = "blend": everything else is drawn before there is a mirror.
vec4 mirrored(vec3 pos, vec3 normal) {
    if (view.mirror.picture == 0) {
        return vec4(0);
    }
    const vec4 calm = view.mirror.view_proj * vec4(pos, 1);
    const vec3 way = reflect(pos - view.eye, normal);
    const ivec2 size = textureSize(mleTexture2D(view.mirror.depth), 0);
    vec2 at = calm.xy / calm.w * 0.5 + 0.5;
    // How far is it to what is seen there, compared with the way from the eye to the water? Waves bend a high wall more than its foot. The first guess is what
    // calm water would show, and where that is nothing, something not far away.
    float far = 0.25;
    for (int i = 0; i < 3; ++i) {
        const float depth = mleFetch2D(view.mirror.depth, clamp(ivec2(at * size), ivec2(0), size - 1), 0).r;
        far = depth > 0 ? clamp(view.near / depth / calm.w - 1, 0, 50) : far;
        const vec4 p = view.mirror.view_proj * vec4(pos + way * far, 1);
        at = p.xy / max(p.w, 1e-3) * 0.5 + 0.5;
    }
    // When its picture is smaller than what somebody sees, it gets soft instead of having steps. Bright pixels count less, or their steps would stay.
    const vec2 soft = 0.45 * clamp(view.size / size - 1, 0, 1) / size;
    vec4 sum = vec4(0);
    float weights = 0;
    for (int i = 0; i < 8; ++i) {
        const float angle = float(i) * 2.4;
        const vec4 one = mleTex2D(view.mirror.picture, LINEAR_CLAMP, at + vec2(cos(angle), sin(angle)) * sqrt(float(i) + 0.5) * soft, 0);
        const float weight = 1 / (1 + max(one.r, max(one.g, one.b)));
        sum += one * weight;
        weights += weight;
    }
    return sum / weights;
}

// From here on it is for Scene.
layout(constant_id = 0) const uint KIND = SURFACE_SOLID;
layout(constant_id = 1) const uint ALPHA = ALPHA_OPAQUE;
layout(location = 0) in vec3 mle_in_normal;
layout(location = 1) in vec4 mle_in_tangent;
layout(location = 2) in vec2 mle_in_uv;
layout(location = 3) in vec4 mle_in_color;
layout(location = 4) in vec3 mle_in_pos;
layout(location = 5) flat in uint mle_in_occluder;
layout(location = 6) flat in float mle_in_opacity;
layout(location = 7) flat in float mle_in_glow;
layout(location = 8) flat in float mle_in_moves;
layout(location = 9) in vec3 mle_in_before;
layout(location = 10) flat in uint mle_in_flash;

const float FLASH_LIGHT = 2;  // Of a flash with its full strength, see SceneModel::flash

// After the surface of a game, so that this flashes too. Holes stay holes, and what is see-through stays see-through.
void addFlash(inout Surface s) {
    const vec4 flash = unpackUnorm4x8(mle_in_flash);
    if (flash.a > 0) {
        const vec3 color = fromSrgb(flash.rgb);
        const vec3 own = s.emission * (1 - flash.a);
        s.albedo = mix(s.albedo, color, flash.a);
        s.emission = own + color * FLASH_LIGHT * flash.a;
        // Only its own light is for its surroundings. Otherwise each hit would light the ground around it for a few pictures, and that flickers.
        s.glow *= dot(own, vec3(1)) / max(dot(s.emission, vec3(1)), 1e-6);
    }
}

// Light and fog, times alpha
vec4 seeThrough(Surface s, float alpha) {
    const vec2 uv = aroundPlace(gl_FragCoord.xy / view.size, mle_in_pos);
    const vec3 to_eye = normalize(view.eye - mle_in_pos);
    const vec3 color = s.emission + directLight(s, mle_in_pos, to_eye) + ambient(s, uv, to_eye);
    return vec4(cleanLight(inFog(color, fogAt(uv, mle_in_pos))) * alpha, alpha);
}

void main() {
    const MaterialData m = pc.materials.data[pc.material];
    const vec4 base = baseColor(m, mle_in_uv, mle_in_color);
    const vec3 orm = lookAt(m.orm_tex, mle_in_uv).rgb;
    const vec3 emission = m.emission * lookAt(m.emission_tex, mle_in_uv).rgb;
    vec2 bump = vec2(0);
    if (m.normal_tex != NO_PICTURE) {
        bump = mleTex2D(m.normal_tex, ANISO_REPEAT, mle_in_uv).xy * 2 - 1;
    }
    const float side = gl_FrontFacing ? 1 : -1;
    const vec3 smooth_normal = normalize(mle_in_normal);
    vec3 n = smooth_normal;
    if (bump != vec2(0)) {
        const vec3 t = normalize(mle_in_tangent.xyz - n * dot(n, mle_in_tangent.xyz));
        const vec3 b = cross(n, t) * mle_in_tangent.w;
        const float up = sqrt(max(1 - dot(bump, bump), 0));
        n = normalize(mat3(t, b, n) * vec3(bump * m.normal_strength, up));
    }
    Surface s = Surface(base.rgb, mix(1, orm.r, m.occlusion_strength), n * side, m.roughness * orm.g, emission, 1, m.metallic * orm.b, mle_in_occluder);
    float alpha = base.a;
    surface(SurfaceInput(mle_in_pos, mle_in_uv, mle_in_color, smooth_normal * side), s, alpha);
    addFlash(s);
    if (ALPHA == ALPHA_MASK && alpha < m.cutoff) {
        discard;
        return;
    }
    if (KIND == SURFACE_SOLID) {
        s.glow *= mle_in_glow;
        writeSurface(s);
        if (mle_in_moves > 0) {
            const vec2 way = clamp(motionOf(mle_in_pos, mle_in_before), -1000, 1000);
            mle_extra.ba = vec2(abs(way.x) < 1e-3 ? 1e-3 : way.x, way.y);  // Exactly 0 is for what stands.
        }
    } else if (KIND == SURFACE_CLEAR) {
        mle_albedo = seeThrough(s, (ALPHA == ALPHA_BLEND ? clamp(alpha, 0, 1) : 1) * mle_in_opacity);
    }
}
#endif
