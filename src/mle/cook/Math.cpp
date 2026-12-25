#include "Math.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace mle::cook {
bool isSane(const mat4f& m) {
    for (glm::length_t i = 0; i < 16; ++i) {
        if (const f32 v = m[i / 4][i % 4]; sane(v) != v) {
            return false;
        }
    }
    return true;
}

std::pair<f64, f64> sinCos(f64 degrees) {
    const f64 rest = std::fmod(degrees, 360.0);
    const f64 quarters = std::round(rest / 90.0);
    const f64 x = (rest - (quarters * 90.0)) * (std::numbers::pi / 180.0);
    std::array<f64, 2> sums{};  // Of cosine and sine
    f64 term = 1.0;
    for (usize n = 0; n < 18; ++n) {
        sums.at(n % 2) += n % 4 < 2 ? term : -term;
        term *= x / as<f64>(n + 1);
    }
    const auto [cosine, sine] = sums;
    switch (as<u32>(as<int>(quarters)) & 3U) {
        case 0:
            return {sine, cosine};
        case 1:
            return {cosine, -sine};
        case 2:
            return {-sine, -cosine};
        default:
            return {-cosine, sine};
    }
}

quat fromEuler(vec3f degrees) {
    const auto around = [&](glm::length_t axis) {
        const auto [sine, cosine] = sinCos(as<f64>(degrees[axis]) * 0.5);
        vec3f part{0.0F};
        part[axis] = as<f32>(sine);
        return quat{as<f32>(cosine), part};
    };
    return around(2) * around(1) * around(0);
}

quat slerp(quat a, quat b, f32 t) {
    const f64 dot = glm::dot(a, b);
    const f64 cosine = std::min(std::abs(dot), 1.0);
    // sin(t * angle) / sin(angle) as a series in (cosine - 1). Each term is less than half of the one before.
    const auto weight = [&](f64 part) {
        f64 term = part;
        f64 sum = part;
        for (int i = 1; i <= 32; ++i) {
            term *= ((part * part) - (i * i)) / (i * ((2 * i) + 1)) * (cosine - 1.0);
            sum += term;
        }
        return as<f32>(sum);
    };
    return glm::normalize((a * weight(1.0 - t)) + (b * (dot < 0.0 ? -weight(t) : weight(t))));
}

Transform decompose(const mat4f& m) {
    if (!isSane(m)) {
        return {};
    }
    Transform ret{.position = vec3f{m[3]}};
    mat3f axes{0.0F};
    for (glm::length_t i = 0; i < 3; ++i) {
        const vec3f axis{m[i]};
        ret.scale[i] = glm::length(axis);
        axes[i] = ret.scale[i] > 0.0F ? axis / ret.scale[i] : axis;
    }
    for (glm::length_t i = 0; i < 3; ++i) {
        if (ret.scale[i] == 0.0F) {
            axes[i] = glm::cross(axes[(i + 1) % 3], axes[(i + 2) % 3]);
        }
    }
    if (glm::determinant(axes) < 0.0F) {
        ret.scale.x = -ret.scale.x;
        axes[0] = -axes[0];
    }
    ret.rotation = glm::normalize(glm::quat_cast(axes));
    return ret;
}

vec2<i16> packDirection(vec3f v) {
    v /= std::abs(v.x) + std::abs(v.y) + std::abs(v.z);
    const auto fold = [](f32 a, f32 b) { return (1.0F - std::abs(b)) * (a < 0.0F ? -1.0F : 1.0F); };
    const vec2f p = v.z < 0.0F ? vec2f{fold(v.x, v.y), fold(v.y, v.x)} : vec2f{v};
    return vec2<i16>{glm::round(p * 32767.0F)};
}
}  // namespace mle::cook
