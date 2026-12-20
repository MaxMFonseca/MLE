#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
#include "shaders/noise.glsl"
#include "shaders/sky.glsl"

// The sky of src/Sky.cpp, with sun or moon, stars and clouds. Parameters: clouds, stars
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec3 dir = normalize(i.pos - view.eye);
    const float up = max(dir.z, 0);
    const float is_night = night();
    vec3 color = skyAt(dir);

    // Each cell of the sky has one star or none.
    const vec2 grid = dir.xy / (1 + dir.z) * 90;
    const vec2 cell = floor(grid);
    const float bright = hash(cell);
    const vec2 place = 0.2 + 0.6 * vec2(hash(cell + 17), hash(cell + 41));
    const float size = 0.05 + 0.06 * hash(cell + 5);
    const float star = step(0.8, bright) * (1 - smoothstep(size * 0.4, size + fwidth(grid.x), length(fract(grid) - place)));
    color += star * parameter(1) * is_night * is_night * (0.15 + 0.5 * hash(cell + 3)) * smoothstep(0.02, 0.2, up) * (0.8 + 0.2 * sin(view.time * 2 + 40 * bright));

    const float disc = mix(0.99935, 0.9990, is_night);
    const vec3 of_disc = view.light.sun * mix(3.0, 1.6, is_night) + mix(vec3(0.6, 0.3, 0.1) * dusk(), vec3(0.3, 0.33, 0.4), is_night);
    color = mix(color, of_disc, smoothstep(disc, disc + 0.00025, dot(dir, view.light.sun_dir)));

    const vec2 at = dir.xy / (up + 0.12) * 1.1 + view.time * vec2(0.012, 0.005);
    const float shape = 0.55 * noise(at) + 0.28 * noise(at * 2.1 + 3) + 0.17 * noise(at * 4.7 + 9);
    const float cloud = smoothstep(0.5, 0.68, shape) * smoothstep(0.015, 0.12, up) * parameter(0);
    const vec3 of_cloud = mix(color, view.light.sky * 1.5, 0.5) * 1.1 + view.light.sun * (0.14 + 0.4 * pow(max(dot(dir, view.light.sun_dir), 0), 6));
    color = mix(color, of_cloud, cloud);

    s.emission = color;
    s.albedo = vec3(0);
    s.normal = -dir;
    alpha = 1;
}
