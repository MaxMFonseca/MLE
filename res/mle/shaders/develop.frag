#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/finish.h"
#include "mle/shaders/mips.glsl"

// Exposure, bloom, vignette, tone curve and grading: from light without a limit to a picture

MLE_PUSH(DevelopPC, pc)
layout(location = 0) out vec4 picture;

// Up to 0.76 nothing changes. Brighter colors get closer and closer to 1, and very bright ones slowly turn white. So fire stays orange and
// does not become yellow. This is PBR Neutral by Khronos, https://github.com/KhronosGroup/ToneMapping (Apache 2.0), with two changes. Its lower part
// makes dark colors darker, and middle grey too, so it is not here. And colors turn white about half as fast: 0.08 was 0.15.
vec3 toneCurve(vec3 color) {
    const float start = 0.76;
    const float peak = peakOf(color);
    if (peak <= start) {
        return color;
    }
    const float space = 1 - start;
    const float new_peak = 1 - space * space / (peak - start + space);
    const float white = 1 - 1 / (0.08 * (peak - new_peak) + 1);
    return mix(color * (new_peak / peak), vec3(new_peak), white);
}

// Between the 8 closest colors of the table
vec3 graded(vec3 color) {
    const vec3 place = toSrgb(color) * (GRADING_STEPS - 1);
    const float blue = min(floor(place.b), GRADING_STEPS - 2);
    const vec2 uv = (place.rg + 0.5) / vec2(GRADING_STEPS * GRADING_STEPS, GRADING_STEPS);
    const vec3 a = mleTex2D(pc.table, LINEAR_CLAMP, uv + vec2(blue / GRADING_STEPS, 0), 0).rgb;
    const vec3 b = mleTex2D(pc.table, LINEAR_CLAMP, uv + vec2((blue + 1) / GRADING_STEPS, 0), 0).rgb;
    return fromSrgb(mix(a, b, place.b - blue));
}

void main() {
    const vec2 place = gl_FragCoord.xy + pc.corner;
    const vec4 lit = mleFetch2D(pc.lit, ivec2(place), 0);
    vec3 color = cleanLight(lit.rgb) * pc.exposure;
    if (pc.bloom != 0) {
        // What gets into the surroundings is missing in the pixel.
        color = max(color + pc.bloom_share * (doubled(pc.bloom, place).rgb - min(color, pc.bloom_limit)), 0);
    }
    const vec2 from_middle = gl_FragCoord.xy / pc.size * 2 - 1;
    color = toneCurve(color * (1 - pc.vignette * 0.5 * dot(from_middle, from_middle)));
    if (pc.table != 0) {
        color = graded(color);
    }
    picture = vec4(dither(color, gl_FragCoord.xy), lit.a);
}
