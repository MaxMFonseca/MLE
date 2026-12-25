#pragma once

#include <cmath>
#include <utility>

#include "File.h"

namespace mle::cook {
// Only with operations that give the same bits on every system: + - * / and square roots. Functions like std::sin() and std::pow() do not.

/// The number, or 0 when it is none or so large that only a damaged file has it. The square of a length made of the others still fits into a f32.
inline f32 sane(f32 v) {
    return std::abs(v) < 1e12F ? v : 0.0F;
}
bool isSane(const mat4f& m);

/// Sine and cosine of an angle in degrees, exact for right angles
std::pair<f64, f64> sinCos(f64 degrees);
/// Degrees around x, then y, then z
quat fromEuler(vec3f degrees);
/// Goes the short way with constant speed, as glTF wants it.
quat slerp(quat a, quat b, f32 t);

/// The transform with the same effect. What none can have, like a shear, gets lost. A matrix that is not sane has no effect.
Transform decompose(const mat4f& m);

/// The opposite of unpackDirection()
vec2<i16> packDirection(vec3f v);
}  // namespace mle::cook
