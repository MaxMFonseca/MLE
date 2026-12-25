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

// From 0 to 1: how much the fog hides of something at this place
float fogAmount(vec3 pos) {
    const float way = distance(view.eye, pos);
    const float mist = mistBetween(min(pos.z, view.eye.z), max(abs(view.eye.z - pos.z), 0.01));
    const float left = exp(-mist * way - view.fog.haze * max(way - view.fog.clear, 0));
    const float edge = view.fog.edge_width > 0 ? smoothstep(-view.fog.edge_width, 0, beyondEdge(pos.xy)) : 0;
    return 1 - left * (1 - edge);
}

// The color of the fog, times how much it hides, and how much it hides. uv is the place in the picture.
vec4 fogAt(vec2 uv, vec3 pos) {
    const float amount = fogAmount(pos);
    // Drops send light to all sides, so the eye gets a quarter of the sun that a white card would send back.
    return vec4(view.fog.color * (fluence(uv) + 0.25 * view.light.sun) * amount, amount);
}
vec3 inFog(vec3 color, vec4 fog) { return color * (1 - fog.a) + fog.rgb; }
#endif
