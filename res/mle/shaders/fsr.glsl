#ifndef MLE_SHADERS_FSR_GLSL
#define MLE_SHADERS_FSR_GLSL

// Enlarges a finished picture and keeps its edges sharp: FidelityFX Super Resolution 1.0.2 by AMD in a short form,
// https://github.com/GPUOpen-Effects/FidelityFX-FSR. Its licence is at the end of this file.
#include "mle/shaders/heap.glsl"

// Both work with colors about as the eye sees them. Alpha gets the same as they do, because it has been multiplied into them.
vec4 pixelAt(TexId src, ivec2 pixel) { return sqrt(mleFetch2D(src, clamp(pixel, ivec2(0), textureSize(mleTexture2D(src), 0) - 1), 0)); }

// How much the brightness changes in the middle of 5 pixels in a cross, and how clearly this is an edge: from 0 to 2
vec3 slopeAt(float middle, float left, float right, float above, float below) {
    const vec2 change = vec2(right - left, below - above);
    const vec2 most = max(abs(vec2(right, below) - middle), abs(middle - vec2(left, above)));
    const vec2 clear = clamp(abs(change) / max(most, 1e-5), 0, 1);
    return vec3(change, dot(clear, clear));
}

// EASU: at a place in a picture, in pixels like gl_FragCoord. A small Lanczos filter that is turned and stretched along the edge there.
vec4 enlarge(TexId src, vec2 place) {
    const ivec2 first = ivec2(floor(place - 0.5));
    const vec2 part = place - 0.5 - vec2(first);
    vec4 pixels[4][4];
    float bright[4][4];
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            pixels[y][x] = pixelAt(src, first + ivec2(x, y) - 1);
            bright[y][x] = dot(pixels[y][x].rgb, vec3(0.5, 1, 0.5));
        }
    }

    // Of the 4 pixels around the place, each as much as it is close
    vec3 slope = vec3(0);
    for (int y = 1; y <= 2; ++y) {
        for (int x = 1; x <= 2; ++x) {
            const float weight = (x == 1 ? 1 - part.x : part.x) * (y == 1 ? 1 - part.y : part.y);
            slope += weight * slopeAt(bright[y][x], bright[y][x - 1], bright[y][x + 1], bright[y - 1][x], bright[y + 1][x]);
        }
    }
    const float steep2 = dot(slope.xy, slope.xy);
    const vec2 across = steep2 < 1.0 / 32768 ? vec2(1, 0) : slope.xy * inversesqrt(steep2);
    const float edge = slope.z * slope.z * 0.25;
    const float stretch = 1 / max(abs(across.x), abs(across.y));  // Pixels are further apart in a diagonal.
    const vec2 scale = vec2(1 + (stretch - 1) * edge, 1 - 0.5 * edge);
    const float lobe = 0.5 - 0.29 * edge;

    vec4 sum = vec4(0);
    float weights = 0;
    vec4 least = vec4(1);
    vec4 most = vec4(0);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            const bool inner_x = x == 1 || x == 2;
            const bool inner_y = y == 1 || y == 2;
            if (!inner_x && !inner_y) {
                continue;  // The corners are too far away.
            }
            if (inner_x && inner_y) {
                least = min(least, pixels[y][x]);
                most = max(most, pixels[y][x]);
            }
            const vec2 to = vec2(x, y) - 1 - part;
            const vec2 turned = vec2(dot(to, across), dot(to, vec2(-across.y, across.x))) * scale;
            const float distance2 = min(dot(turned, turned), 1 / lobe);
            // Close to Lanczos 2, without sines
            const float base = 0.4 * distance2 - 1;
            const float window = lobe * distance2 - 1;
            const float weight = (25.0 / 16 * base * base - 9.0 / 16) * window * window;
            sum += weight * pixels[y][x];
            weights += weight;
        }
    }
    const vec4 color = clamp(sum / weights, least, most);  // No lines next to edges
    return color * color;
}

// RCAS: as sharp as it gets without a color beyond black or white. amount goes from 0 to 1.
vec4 sharpen(TexId src, ivec2 pixel, float amount) {
    const vec4 middle = pixelAt(src, pixel);
    const vec4 above = pixelAt(src, pixel - ivec2(0, 1));
    const vec4 below = pixelAt(src, pixel + ivec2(0, 1));
    const vec4 left = pixelAt(src, pixel - ivec2(1, 0));
    const vec4 right = pixelAt(src, pixel + ivec2(1, 0));
    const vec3 least = min(min(above, below), min(left, right)).rgb;
    const vec3 most = max(max(above, below), max(left, right)).rgb;
    const vec3 to_black = min(least, middle.rgb) / max(4 * most, 1e-5);
    const vec3 to_white = (1 - max(most, middle.rgb)) / min(4 * least - 4, -1e-5);
    const vec3 lobes = max(-to_black, to_white);
    const float lobe = clamp(max(lobes.r, max(lobes.g, lobes.b)), -0.1875, 0) * amount;
    const vec4 color = clamp((lobe * (above + below + left + right) + middle) / (4 * lobe + 1), 0, 1);
    return color * color;
}

/*
Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
IN THE SOFTWARE.
*/
#endif
