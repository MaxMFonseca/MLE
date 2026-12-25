#ifndef MLE_LIGHT_GLSL
#define MLE_LIGHT_GLSL

// What light does with a surface: the same for everything in the world, so water, grass and smoke have the same light as the ground below them.
// For passes that call Lights::sample() and give Lights::view() to p.view(). In all kinds of shaders:
//
//   #include "mle/light.glsl"
//   ... vec3 color = s.emission + directLight(s, pos, to_eye) + ambient(s);
//
// All light has one unit, see LightData in mle/shaders/view.h.

#include "mle/gbuffer.glsl"

// What gets to a surface, or leaves it
struct Light {
    vec3 diffuse;   // How bright a white card looks in its place. The same from everywhere.
    vec3 specular;  // What it reflects like a mirror, to the eye
};

// What a surface does with light, as far as it is the same for all lights: GGX with the height-correlated Smith term, and Lambert.
struct Reflector {
    vec3 normal;
    vec3 to_eye;
    float n_eye;    // Cosine of the angle between these two
    vec3 straight;  // The part that it reflects when the light comes straight
    float a2;       // Roughness to the 4th power
    float smith;    // The half of the Smith term that belongs to the eye
};

float pow2(float x) { return x * x; }
float pow5(float x) { return pow2(x * x) * x; }

// to_eye has length 1.
Reflector reflector(Surface s, vec3 to_eye) {
    // On anything smoother, the reflection of a light without a size is smaller than a pixel, and flickers.
    const float roughness = max(s.roughness, 0.1);
    Reflector r;
    r.normal = s.normal;
    r.to_eye = to_eye;
    r.n_eye = max(dot(s.normal, to_eye), 0.05);  // Surfaces with bent normals can look away from the eye.
    r.straight = mix(vec3(0.04), s.albedo, s.metal);
    r.a2 = pow2(roughness * roughness);
    r.smith = sqrt(r.n_eye * r.n_eye * (1 - r.a2) + r.a2);
    return r;
}

// The color of what is not reflected like a mirror
vec3 diffuseColor(Surface s) { return s.albedo * (1 - s.metal); }

// Adds one light. to_light has length 1, and color is how bright a white card looks that faces it.
void addLight(inout Light light, Reflector r, vec3 to_light, vec3 color) {
    const float n_light = dot(r.normal, to_light);
    if (!(n_light > 0)) {
        return;
    }
    const vec3 sum = r.to_eye + to_light;
    const vec3 middle = sum * inversesqrt(max(dot(sum, sum), 1e-8));
    const float n_middle = min(dot(r.normal, middle), 1);
    const float distribution = r.a2 / pow2(n_middle * n_middle * (r.a2 - 1) + 1);  // Times pi, because of the unit of light
    const float smith = 0.5 / (n_light * r.smith + r.n_eye * sqrt(n_light * n_light * (1 - r.a2) + r.a2));
    const vec3 fresnel = r.straight + (1 - r.straight) * pow5(1 - clamp(dot(r.to_eye, middle), 0, 1));
    light.diffuse += color * n_light;
    light.specular += color * fresnel * (n_light * distribution * smith);
}

// What the eye sees of it. No surface sends back more light than it gets: what is reflected like a mirror is missing in the rest.
vec3 shade(Light light, Surface s, Reflector r) {
    // Close to the exact part for all roughnesses, and never clearly below it.
    const vec3 reflected = r.straight + (1 - r.straight) * (mix(0.05, 1.0, pow2(1 - sqrt(r.a2))) * pow5(1 - r.n_eye));
    return light.diffuse * diffuseColor(s) * (1 - reflected) + light.specular;
}

// From 0 to 1: how much of the sun gets to a place. The normal is the one of its surface.
float sunShadow(vec3 pos, vec3 normal) {
    const TexId map = view.light.shadow_map;
    if (map == 0) {
        return 1;
    }
    // Along the normal, as far as the filter is wide: then no surface throws a shadow on itself, however steep it is.
    vec3 place = (view.light.shadow * vec4(pos + normal * view.light.shadow_offset, 1)).xyz;
    place.z = max(place.z, 0);  // What is behind the end of the map is in the sun when nothing in the map is in the way.
    // The weights of 6x6 pixels get less with the distance, up to SHADOW_RADIUS. Two neighbours are one sample between them, so 3x3 are enough.
    const float size = float(textureSize(mleTexture2D(map), 0).x);
    const vec2 pixel = (place.xy * 0.5 + 0.5) * size - 0.5;
    const vec2 part = fract(pixel);
    const vec2 weights[3] = vec2[](3 - 2 * part, vec2(5), 1 + 2 * part);
    const vec2 places[3] = vec2[]((2 - part) / weights[0] - 2, (2 + part) / 5, part / weights[2] + 2);
    float sum = 0;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            const vec2 at = floor(pixel) + 0.5 + vec2(places[x].x, places[y].y);
            sum += weights[x].x * weights[y].y * mleShadow2D(map, at / size, place.z);
        }
    }
    return sum / 81;
}

// Which tile has the lamps for a place in the world
uint lampTile(vec3 pos) {
    const vec4 p = view.view_proj * vec4(pos, 1);
    const vec2 pixel = (p.xy / p.w * 0.5 + 0.5) * view.size;
    const uvec2 tiles = (uvec2(view.size) + LAMP_TILE - 1) / LAMP_TILE;
    const uvec2 tile = min(uvec2(max(pixel, 0)) / LAMP_TILE, tiles - 1);
    return tile.y * tiles.x + tile.x;
}

// Of the sun and all lamps. Only places in the picture have the right lamps.
Light lightAt(Reflector r, vec3 pos) {
    Light light = Light(vec3(0), vec3(0));
    if (dot(r.normal, view.light.sun_dir) > 0) {
        addLight(light, r, view.light.sun_dir, view.light.sun * sunShadow(pos, r.normal));
    }
    const uint tile = lampTile(pos);
    for (uint word = 0; word < view.light.lamp_words; ++word) {
        for (uint bits = view.light.tiles.data[tile].lamps[word]; bits != 0; bits &= bits - 1) {
            const LampData lamp = view.light.lamps.data[word * 32 + findLSB(bits)];
            const vec3 way = lamp.pos - pos;
            const float distance2 = dot(way, way);
            const float left = 1 - pow2(distance2 * lamp.fade);
            if (left > 0) {
                addLight(light, r, way * inversesqrt(max(distance2, 1e-12)), lamp.color * (left * left / max(distance2, lamp.size2)));
            }
        }
    }
    return light;
}

// What the eye sees of the sun and the lamps on a surface. to_eye has length 1.
vec3 directLight(Surface s, vec3 pos, vec3 to_eye) {
    const Reflector r = reflector(s, to_eye);
    return shade(lightAt(r, pos), s, r);
}

// Light that comes from all around, as a white card with this normal shows it. uv is the place in the picture.
vec3 indirect(vec2 uv, vec3 normal) { return mix(view.light.ground, view.light.sky, 0.5 + 0.5 * normal.z); }
// The same for smoke and dust, which get it from all sides
vec3 fluence(vec2 uv) { return 0.5 * (view.light.ground + view.light.sky); }

// What the eye sees of the light from all around when nothing is in its way
vec3 ambient(Surface s) { return s.albedo * s.occlusion * indirect(vec2(0), s.normal); }
#endif
