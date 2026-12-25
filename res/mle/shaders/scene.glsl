#ifndef MLE_SCENE_GLSL
#define MLE_SCENE_GLSL

#include "mle/shaders/heap.glsl"
#include "mle/shaders/scene.h"

MLE_PUSH(ScenePC, pc)

// A picture of a material, or white without one
vec4 lookAt(TexId tex, vec2 uv) { return tex != NO_PICTURE ? mleTex2D(tex, ANISO_REPEAT, uv) : vec4(1); }

vec4 baseColor(MaterialData m, vec2 uv, vec4 color) {
    vec4 base = lookAt(m.base_color_tex, uv);
    if ((m.flags & MATERIAL_PREMULTIPLIED) != 0) {
        base.rgb /= max(base.a, 1e-3);
    }
    return base * m.base_color * color;
}
#endif
