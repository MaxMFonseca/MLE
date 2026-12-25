#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/finish.h"
#include "mle/shaders/mips.glsl"

MLE_PUSH(BlurPC, pc)
layout(location = 0) out vec4 picture;

void main() {
    const vec4 color = mix(mleFetch2D(pc.picture, ivec2(gl_FragCoord.xy), 0), doubled(pc.small, gl_FragCoord.xy), pc.share);
    picture = vec4(dither(color.rgb, gl_FragCoord.xy), color.a);
}
