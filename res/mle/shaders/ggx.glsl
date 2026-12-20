#ifndef MLE_GGX_GLSL
#define MLE_GGX_GLSL

// How bright the reflection of a light is on something rough, for a light that makes a white card with the power 1 as bright as 1: GGX with the
// height-correlated Smith term. All of these numbers are cosines, but a2 is the roughness to the 4th power.
float smithOf(float cosine, float a2) { return sqrt(cosine * cosine * (1 - a2) + a2); }
// eye_smith: smithOf(n_eye, a2), which is the same for all lights
float ggx(float n_light, float n_eye, float n_middle, float eye_smith, float a2) {
    const float around = n_middle * n_middle * (a2 - 1) + 1;
    const float distribution = a2 / (around * around);  // Times pi, because of the unit of light
    return n_light * distribution * 0.5 / (n_light * eye_smith + n_eye * smithOf(n_light, a2));
}
#endif
