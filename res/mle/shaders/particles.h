#ifndef MLE_SHADERS_PARTICLES_H
#define MLE_SHADERS_PARTICLES_H

// particles.vert and particles.frag
#include "mle/shaders/shared.h"

MLE_SHARED_BEGIN
struct ParticleData {
    vec4f color;  // Linear
    vec3f pos;
    f32 cover;
    vec3f right;  // To the middle of its right side
    f32 lit;
    vec3f up;
    f32 soft;  // It fades out in so many meters before something solid.
    TexId picture;
    f32 frame;  // From left to right in the picture, 0 to 1
    f32 frame_width;
    u32 is_premultiplied;  // The picture
};
MLE_PTR(ParticlePtr, ParticleData)

struct ParticlesPC {
    ParticlePtr particles;
    TexId depth;
    u32 pad;
};
MLE_SHARED_END
#endif
