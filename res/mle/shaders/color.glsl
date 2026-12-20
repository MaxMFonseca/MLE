#ifndef MLE_SHADERS_COLOR_GLSL
#define MLE_SHADERS_COLOR_GLSL

// Everything that a shader calculates with is linear. Images in RGBA8_SRGB convert by themselves.

float luminance(vec3 color) { return dot(color, vec3(0.2126, 0.7152, 0.0722)); }
float peakOf(vec3 color) { return max(color.r, max(color.g, color.b)); }

vec3 toSrgb(vec3 color) { return mix(1.055 * pow(color, vec3(1 / 2.4)) - 0.055, 12.92 * color, lessThan(color, vec3(0.0031308))); }
vec3 fromSrgb(vec3 color) { return mix(pow((color + 0.055) / 1.055, vec3(2.4)), color / 12.92, lessThan(color, vec3(0.04045))); }

// Light as it can be: not negative, not endless, and a number. One other pixel would become a black square when the picture is blurred.
vec3 cleanLight(vec3 light, float limit) {
    return mix(vec3(0), min(light, limit), greaterThan(light, vec3(0)));  // Nothing is greater when it is no number.
}
vec3 cleanLight(vec3 light) { return cleanLight(light, 64000.0); }

// For a picture with 8 bits: almost half a step more or less, so slow changes have no stripes. What fits into 8 bits stays as it is. It is rounded
// here, because cards may be a tenth of a step off when they make sRGB, and would put dots on black.
// The pattern is interleaved gradient noise (Jorge Jimenez, Next Generation Post Processing in Call of Duty: Advanced Warfare, 2014).
vec3 dither(vec3 color, vec2 pixel) {
    const float noise = fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715)))) - 0.5;
    return fromSrgb(round(toSrgb(clamp(color, 0, 1)) * 255 + noise * 0.9) / 255);
}
#endif
