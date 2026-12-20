#ifndef MLE_FOG_GLSL
#define MLE_FOG_GLSL

// Fog between the eye and a place. Finish::fog() draws it over everything opaque. Water, smoke and glass, which are drawn after that, do it by
// themselves, in passes that call Lights::sample() and give Lights::view() to p.view():
//
//   #include "mle/fog.glsl"
//   ... color = inFog(color, fogAt(uv, pos));

#include "mle/light.glsl"

// The mist on the ground, on average between a height and one that is `up` above it. Below view.fog.height all of it is as dense, and above it gets
// thinner. No two large numbers are subtracted here, so it is also right when nearly nothing changes.
float mistBetween(float z, float up) {
    const float below = clamp(view.fog.height - z, 0, up);
    const float above = up - below;
    const float fades = above / view.fog.fade;
    const float left = fades > 0.01 ? (1 - exp(-fades)) / fades : 1 - 0.5 * fades;
    return view.fog.density * (below + above * left * exp(-max(z - view.fog.height, 0) / view.fog.fade)) / up;
}

// How far a place is outside of the edge of the map, in units. Inside it is negative.
float beyondEdge(vec2 place) {
    const vec2 beyond = abs(place - view.fog.edge_center) - (view.fog.edge_size - view.fog.edge_radius);
    return length(max(beyond, 0)) + min(max(beyond.x, beyond.y), 0) - view.fog.edge_radius;
}

// From 0 to 1: how much the fog hides of something at this place. `patchy` is how dense the mist is on the way, compared with the average.
float fogAmount(vec3 pos, float patchy) {
    const float way = distance(view.eye, pos);
    const float mist = patchy * mistBetween(min(pos.z, view.eye.z), max(abs(view.eye.z - pos.z), 0.01));
    const float left = exp(-mist * way - view.fog.haze * max(way - view.fog.clear, 0));
    const float edge = view.fog.edge_width > 0 ? smoothstep(-view.fog.edge_width, 0, beyondEdge(pos.xy)) : 0;
    return 1 - left * (1 - edge);
}
float fogAmount(vec3 pos) { return fogAmount(pos, 1); }

// The slices of the volume of FogLight are closer to each other near the eye. From the part of the way through them, 0 to 1, to the depth, and back.
float airDepth(float part, float near, float far) { return mix(near, far, part * sqrt(part)); }
float airPart(float depth, float near, float far) { return pow(clamp((depth - near) / (far - near), 0, 1), 2.0 / 3.0); }

// One slice of the volume, at a place counted in its pixels. Without a sharp bend from one pixel to the next, or everybody would see them around lamps:
// four reads give a cubic B-spline (Sigg and Hadwiger, Fast Third-Order Texture Filtering, GPU Gems 2, chapter 20).
vec4 airSlice(float slice, vec2 at) {
    const vec2 count = view.fog.air_count;
    const vec2 size = count * vec2(FOG_SLICES_ROW, FOG_SLICES / FOG_SLICES_ROW);
    const vec2 corner = count * vec2(mod(slice, FOG_SLICES_ROW), floor(slice / FOG_SLICES_ROW));
    const vec2 low = floor(at - 0.5) + 0.5;
    const vec2 f = at - low;
    const vec2 g = 1 - f;
    const vec2 w0 = g * g * g / 6;
    const vec2 w1 = 2.0 / 3.0 - 0.5 * f * f * (2 - f);
    const vec2 w3 = f * f * f / 6;
    const vec2 left = w0 + w1;
    // A slice must not read the ones next to it.
    const vec2 a = (corner + clamp(low - 1 + w1 / left, vec2(0.5), count - 0.5)) / size;
    const vec2 b = (corner + clamp(low + 1 + w3 / (1 - left), vec2(0.5), count - 0.5)) / size;
    return mix(mix(mleTex2D(view.fog.air, LINEAR_CLAMP, b, 0), mleTex2D(view.fog.air, LINEAR_CLAMP, vec2(a.x, b.y), 0), left.x),
               mix(mleTex2D(view.fog.air, LINEAR_CLAMP, vec2(b.x, a.y), 0), mleTex2D(view.fog.air, LINEAR_CLAMP, a, 0), left.x), left.y);
}

// The average light of the fog between the eye and a depth, and how patchy the mist is there. uv is the place in the picture.
vec4 airAt(vec2 uv, float depth) {
    const float slice = clamp(airPart(depth, view.fog.air_near, view.fog.air_far) * FOG_SLICES - 0.5, 0, FOG_SLICES - 1);
    const float low = min(floor(slice), FOG_SLICES - 2);
    const vec2 at = uv * view.fog.air_scale;
    return mix(airSlice(low, at), airSlice(low + 1, at), slice - low);
}

// The color of the fog, times how much it hides, and how much it hides. uv is the place in the picture.
vec4 fogAt(vec2 uv, vec3 pos) {
    // Without a volume, drops send light to all sides, so the eye gets a quarter of the sun that a white card would send back.
    const vec4 air = view.fog.air != 0 ? airAt(uv, -(view.view * vec4(pos, 1)).z) : vec4(fluence(uv) + 0.25 * view.light.sun, 1);
    const float amount = fogAmount(pos, air.a);
    return vec4(view.fog.color * air.rgb * amount, amount);
}
vec3 inFog(vec3 color, vec4 fog) { return color * (1 - fog.a) + fog.rgb; }
#endif
