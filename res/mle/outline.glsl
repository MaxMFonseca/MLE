#ifndef MLE_OUTLINE_GLSL
#define MLE_OUTLINE_GLSL

// For fragment shaders that draw the mask of Finish::outline(), an image in R8 with the size of the G-buffer. In a pass that samples
// GBuffer::depth, with ViewData::gbuffer.depth from it:
//
//   #include "mle/outline.glsl"
//   ... writeOutline(3, gl_FragCoord.z);  // The third of the outlines
//
// The pass needs a depth image of its own, cleared to 0. Then of several things in one place the closest one that can be seen counts.

#include "mle/gbuffer.glsl"
#include "mle/shaders/finish.h"

layout(location = 0) out float mle_outline;

void writeOutline(uint number, float depth) {
    // A little closer, because the thing itself is in the G-buffer too.
    const bool hidden = depth * 1.001 < readDepth(ivec2(gl_FragCoord.xy));
    mle_outline = float(number + (hidden ? OUTLINE_HIDDEN : 0)) / 255;
    gl_FragDepth = 0.5 * depth + (hidden ? 0 : 0.5);
}
#endif
