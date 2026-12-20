#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/finish.h"
#include "mle/shaders/heap.glsl"

MLE_PUSH(AntialiasPC, pc)
layout(location = 0) out vec4 picture;

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    picture = mleFetch2D(pc.picture, pixel, 0);
    // From the neighbour above, on the left, below, and on the right. Most of the time there is one or none.
    const vec4 shares = vec4(mleFetch2D(pc.shares, pixel, 0).rb, mleFetch2D(pc.shares, pixel + ivec2(0, 1), 0).g,
                             mleFetch2D(pc.shares, pixel + ivec2(1, 0), 0).a);
    const float most = max(max(shares.x, shares.y), max(shares.z, shares.w));
    if (most > 0) {
        const ivec2 to = shares.x == most ? ivec2(0, -1) : shares.y == most ? ivec2(-1, 0) : shares.z == most ? ivec2(0, 1) : ivec2(1, 0);
        picture = mix(picture, mleFetch2D(pc.picture, pixel + to, 0), most);
    }
}
