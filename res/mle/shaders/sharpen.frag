#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/finish.h"
#include "mle/shaders/fsr.glsl"

MLE_PUSH(SharpenPC, pc)
layout(location = 0) out vec4 picture;

void main() { picture = sharpen(pc.picture, ivec2(gl_FragCoord.xy), pc.amount); }
