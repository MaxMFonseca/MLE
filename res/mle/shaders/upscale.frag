#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/finish.h"
#include "mle/shaders/fsr.glsl"

MLE_PUSH(UpscalePC, pc)
layout(location = 0) out vec4 picture;

void main() { picture = enlarge(pc.picture, gl_FragCoord.xy * pc.step); }
