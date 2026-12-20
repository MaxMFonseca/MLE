#ifndef MLE_SHADERS_NORMAL_GLSL
#define MLE_SHADERS_NORMAL_GLSL

// A direction as a place in a square from -1 to 1, with straight up in the middle: an octahedron, unfolded.
vec2 packNormal(vec3 n) {
    const float sum = abs(n.x) + abs(n.y) + abs(n.z);
    if (!(sum > 1e-20 && sum < 1e20)) {
        return vec2(0);
    }
    n /= sum;
    return n.z >= 0 ? n.xy : (1 - abs(n.yx)) * vec2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
}
vec3 unpackNormal(vec2 p) {
    const float z = 1 - abs(p.x) - abs(p.y);
    const float below = max(-z, 0);
    return normalize(vec3(p.x >= 0 ? p.x - below : p.x + below, p.y >= 0 ? p.y - below : p.y + below, z));
}
// The same as two numbers with 10 bits. Whole ones, so the middle is exact on all cards.
vec2 packNormal10(vec3 n) { return (round(packNormal(n) * 511) + 511) / 1023; }
vec3 unpackNormal10(vec2 p) { return unpackNormal(vec2(ivec2(p * 1023 + 0.5) - 511) / 511); }
#endif
