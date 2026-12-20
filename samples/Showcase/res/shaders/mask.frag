#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/outline.glsl"
#include "shaders/mask.h"

MLE_PUSH(MaskPC, pc)

void main() { writeOutline(pc.outline, gl_FragCoord.z); }
