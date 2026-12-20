#ifndef MLE_LIGHT_GLSL
#define MLE_LIGHT_GLSL

// What light does with a surface: the same for everything in the world, so water, grass and smoke have the same light as the ground below them.
// For passes that call Lights::sample() and give Lights::view() to p.view(). In all kinds of shaders:
//
//   #include "mle/light.glsl"
//   ... vec3 color = s.emission + directLight(s, pos, to_eye) + ambient(s, gl_FragCoord.xy / view.size, to_eye);
//
// All light has one unit, see LightData in mle/shaders/view.h.

#include "mle/gbuffer.glsl"
#include "mle/shaders/ggx.glsl"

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
    r.smith = smithOf(r.n_eye, r.a2);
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
    const vec3 fresnel = r.straight + (1 - r.straight) * pow5(1 - clamp(dot(r.to_eye, middle), 0, 1));
    light.diffuse += color * n_light;
    light.specular += color * fresnel * ggx(n_light, r.n_eye, n_middle, r.smith, r.a2);
}

// How much of the light from all sides it reflects like a mirror. Close to the exact part for all roughnesses, and never clearly below it.
vec3 reflectedPart(Reflector r) { return r.straight + (1 - r.straight) * (mix(0.05, 1.0, pow2(1 - sqrt(r.a2))) * pow5(1 - r.n_eye)); }

// What the eye sees of it. No surface sends back more light than it gets: what is reflected like a mirror is missing in the rest.
vec3 shade(Light light, Surface s, Reflector r) { return light.diffuse * diffuseColor(s) * (1 - reflectedPart(r)) + light.specular; }

// How a shadow map is seen without its pixels: the weights of 6x6 of them get less with the distance, up to SHADOW_RADIUS. Two neighbours are one sample
// between them, so 3x3 are enough. The sum of their weights is 81.
struct ShadowFilter {
    vec2 weights[3];
    vec2 places[3];  // From the pixel floor(pixel) + 0.5
};
ShadowFilter shadowFilter(vec2 pixel) {
    const vec2 part = fract(pixel);
    const vec2 weights[3] = vec2[](3 - 2 * part, vec2(5), 1 + 2 * part);
    return ShadowFilter(weights, vec2[]((2 - part) / weights[0] - 2, (2 + part) / 5, part / weights[2] + 2));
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
    const float size = float(textureSize(mleTexture2D(map), 0).x);
    const vec2 pixel = (place.xy * 0.5 + 0.5) * size - 0.5;
    const ShadowFilter f = shadowFilter(pixel);
    float sum = 0;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            const vec2 at = floor(pixel) + 0.5 + vec2(f.places[x].x, f.places[y].y);
            sum += f.weights[x].x * f.weights[y].y * mleShadow2D(map, at / size, place.z);
        }
    }
    return sum / 81;
}

// The same for a place in the air, with only one sample
float sunShadow(vec3 pos) {
    const TexId map = view.light.shadow_map;
    if (map == 0) {
        return 1;
    }
    const vec3 place = (view.light.shadow * vec4(pos, 1)).xyz;
    return mleShadow2D(map, place.xy * 0.5 + 0.5, max(place.z, 0));
}

// Where a place is in the maps of a lamp: the pixel, the layer and the depth. `from` goes from the lamp to it. See LampShadows::sideOf().
vec4 lampSide(LampData lamp, vec3 from, float size) {
    const vec3 way = abs(from);
    const int axis = way.x >= way.y && way.x >= way.z ? 0 : way.y >= way.z ? 1 : 2;
    const vec2 at = vec2(from[(axis + 1) % 3], from[(axis + 2) % 3]) / way[axis] * (1 - 2 * (SHADOW_RADIUS + 1) / size);
    const uint layer = lamp.shadow + 2 * axis + (from[axis] < 0 ? 1 : 0);
    return vec4((at * 0.5 + 0.5) * size, layer, min(LAMP_NEAR / way[axis], 1));
}

// From 0 to 1: how much of a lamp gets to a place, for a surface with this normal
float lampShadow(LampData lamp, vec3 pos, vec3 normal) {
    if (lamp.shadow_strength == 0) {
        return 1;
    }
    const TexId map = view.light.lamp_map;
    const float size = float(textureSize(mleTexture2DArray(map), 0).x);
    const vec3 from = pos - lamp.pos;
    const vec3 way = abs(from);
    // Along the normal, as far as the filter is wide, like for the sun. Pixels get larger with the distance.
    const float offset = 2 * SHADOW_RADIUS / (size - 2 * (SHADOW_RADIUS + 1)) * max(way.x, max(way.y, way.z));
    const vec4 place = lampSide(lamp, from + normal * offset, size);
    const vec2 pixel = place.xy - 0.5;
    const ShadowFilter f = shadowFilter(pixel);
    float sum = 0;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            const vec2 at = floor(pixel) + 0.5 + vec2(f.places[x].x, f.places[y].y);
            sum += f.weights[x].x * f.weights[y].y * mleShadow2DArray(map, vec3(at / size, place.z), place.w);
        }
    }
    return mix(1, sum / 81, lamp.shadow_strength);
}
// The same for smoke and dust, which have no edges that somebody could see
float lampShadow(LampData lamp, vec3 pos) {
    if (lamp.shadow_strength == 0) {
        return 1;
    }
    const float size = float(textureSize(mleTexture2DArray(view.light.lamp_map), 0).x);
    const vec4 place = lampSide(lamp, pos - lamp.pos, size);
    return mix(1, mleShadow2DArray(view.light.lamp_map, vec3(place.xy / size, place.z), place.w), lamp.shadow_strength);
}

// Which tile has the lamps for a place in the world
uint lampTile(vec3 pos) {
    const vec4 p = view.view_proj * vec4(pos, 1);
    const vec2 pixel = (p.xy / p.w * 0.5 + 0.5) * view.size;
    const uvec2 tiles = (uvec2(view.size) + LAMP_TILE - 1) / LAMP_TILE;
    const uvec2 tile = min(uvec2(max(pixel, 0)) / LAMP_TILE, tiles - 1);
    return tile.y * tiles.x + tile.x;
}

// How bright a white card looks that faces this lamp. `way` goes to the lamp.
vec3 fromLamp(LampData lamp, vec3 way) {
    const float distance2 = dot(way, way);
    const float left = max(1 - pow2(distance2 * lamp.fade), 0);
    return lamp.color * (left * left / max(distance2, lamp.size2));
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
            const vec3 color = fromLamp(lamp, way);
            if (color != vec3(0) && dot(r.normal, way) > 0) {
                addLight(light, r, way * inversesqrt(max(dot(way, way), 1e-12)), color * lampShadow(lamp, pos, r.normal));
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

// For the uv of around() and all that comes from it: where a place of the world, which is at `uv` in this picture, has its light from all around.
vec2 aroundPlace(vec2 uv, vec3 pos) {
    if (view.light.around_moves == 0) {
        return uv;
    }
    const vec4 p = view.light.around_view_proj * vec4(pos, 1);
    return clamp(p.xy / max(p.w, 1e-3) * 0.5 + 0.5, 0, 1);
}

// dot(direction, light), for the light from all around at a place in the picture
vec3 around(vec2 uv, vec4 direction) {
    const vec2 at = uv * view.light.around_scale + view.light.around_offset;
    vec3 light;
    for (int i = 0; i < 3; ++i) {
        light[i] = dot(direction, mleTex2D(view.light.around[i], LINEAR_CLAMP, at, 0));
    }
    return max(light, 0) / 3.14159265;
}

// Light that comes from all around, as a white card with this normal shows it. uv is the place in the picture, 0 to 1: something that floats there gets
// the light of the surface behind it.
vec3 indirect(vec2 uv, vec3 normal) {
    if (view.light.around[0] != 0) {
        return around(uv, vec4(normal, 1));
    }
    return mix(view.light.ground, view.light.sky, 0.5 + 0.5 * normal.z);
}
// The same for smoke and dust, which get it from all sides
vec3 fluence(vec2 uv) {
    if (view.light.around[0] != 0) {
        // The average of max(dot(direction, normal) + number, 0) over all normals
        const vec2 at = uv * view.light.around_scale + view.light.around_offset;
        vec3 light;
        for (int i = 0; i < 3; ++i) {
            const vec4 one = mleTex2D(view.light.around[i], LINEAR_CLAMP, at, 0);
            const float way = length(one.xyz);
            light[i] = way > one.w ? (one.w + way) * (one.w + way) / (4 * way) : one.w;
        }
        return max(light, 0) / 3.14159265;
    }
    return 0.5 * (view.light.ground + view.light.sky);
}

// All light for smoke and dust. They send it to all sides, so the eye gets a quarter of what a white card would send back.
vec3 lightInAir(vec2 uv, vec3 pos) {
    vec3 light = view.light.sun * sunShadow(pos, vec3(0));
    const uint tile = lampTile(pos);
    for (uint word = 0; word < view.light.lamp_words; ++word) {
        for (uint bits = view.light.tiles.data[tile].lamps[word]; bits != 0; bits &= bits - 1) {
            const LampData lamp = view.light.lamps.data[word * 32 + findLSB(bits)];
            light += fromLamp(lamp, lamp.pos - pos) * lampShadow(lamp, pos);
        }
    }
    return fluence(uv) + 0.25 * light;
}

// How much of the light from all around goes to the eye. Metal reflects all of it, and the others count as if they were matte.
vec3 aroundColor(Surface s, vec3 to_eye) {
    return s.metal > 0 ? s.occlusion * mix(s.albedo, reflectedPart(reflector(s, to_eye)), s.metal) : s.occlusion * s.albedo;
}

// What the eye sees of the light from all around
vec3 ambient(Surface s, vec2 uv, vec3 to_eye) {
    vec3 light = indirect(uv, s.normal);
    if (s.metal > 0) {
        const vec3 way = mix(reflect(-to_eye, s.normal), s.normal, s.roughness);
        light = mix(light, indirect(uv, way * inversesqrt(max(dot(way, way), 1e-8))), s.metal);
    }
    return aroundColor(s, to_eye) * light;
}
#endif
