#ifndef SHOWCASE_SKY_GLSL
#define SHOWCASE_SKY_GLSL

// The color of the sky, for the sky itself and for all that mirrors it. After mle/surface.glsl. Its light is that of the day, see src/Mood.cpp, so it always
// fits to what stands below it. `dir` has the length 1.

// Above the horizon is the sun, and not the moon.
bool isDay() { return view.light.sun.r >= view.light.sun.b; }
// From 0 to 1
float night() { return isDay() ? 0 : clamp((view.light.sun_dir.z - 0.08) * 4, 0, 1); }
float dusk() { return exp(-25 * pow(max(view.light.sun_dir.z - 0.07, 0), 2)); }

vec3 skyAt(vec3 dir) {
    const float up = max(dir.z, 0);
    const vec3 sky = view.light.sky;
    vec3 color = sky * mix(vec3(1.35, 1.25, 1.12), vec3(0.55, 0.78, 1.08), smoothstep(0, 0.5, up));
    // Warm where the sun goes down, and a bit on all sides. It has just gone down where the moon is not.
    const vec2 sun = (view.light.sun_dir.xy + vec2(0, 0.4)) * (isDay() ? 1 : -1);
    const float beside = 0.5 + 0.5 * dot(normalize(dir.xy + 1e-4), normalize(sun + 1e-4));
    const vec3 warm = mix(vec3(1.0, 0.33, 0.1), vec3(0.85, 0.36, 0.5), smoothstep(0, 0.4, up));
    color += warm * dusk() * (1 - night()) * exp(-up * 3.4) * (0.16 + 0.75 * beside * beside * beside);
    const float close = max(dot(dir, view.light.sun_dir), 0);
    return color + view.light.sun * (0.05 * pow(close, 12) + 0.18 * pow(close, 160));
}
#endif
