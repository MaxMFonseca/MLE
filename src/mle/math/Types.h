#pragma once

#include <spdlog/fmt/fmt.h>

#include <chrono>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/quaternion.hpp>
#include <limits>
#include <string>
#include <type_traits>

namespace mle {
using namespace std::chrono_literals;  // 1s, 16ms

using f32 = float;
using f64 = double;

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

using i8 = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;

template <typename T>
using vec2 = glm::vec<2, T>;
using vec2f = vec2<f32>;
using vec2d = vec2<f64>;
using vec2u = vec2<u32>;
using vec2i = vec2<i32>;

template <typename T>
using vec3 = glm::vec<3, T>;
using vec3f = vec3<f32>;
using vec3d = vec3<f64>;
using vec3u = vec3<u32>;
using vec3i = vec3<i32>;

template <typename T>
using vec4 = glm::vec<4, T>;
using vec4f = vec4<f32>;
using vec4d = vec4<f64>;
using vec4u = vec4<u32>;
using vec4u8 = vec4<u8>;
using vec4i = vec4<i32>;

using quat = glm::quat;

template <typename T>
using mat2 = glm::mat<2, 2, T>;
using mat2f = mat2<f32>;

template <typename T>
using mat3 = glm::mat<3, 3, T>;
using mat3f = mat3<f32>;

template <typename T>
using mat4 = glm::mat<4, 4, T>;
using mat4f = mat4<f32>;

/// Largest value of a type: max<u32>()
template <typename T>
[[nodiscard]] constexpr T max()
    requires std::is_arithmetic_v<T>
{
    return std::numeric_limits<T>::max();
}

/// Smallest value of a whole number type. For floats this is the smallest one above 0!
template <typename T>
[[nodiscard]] constexpr T min()
    requires std::is_arithmetic_v<T>
{
    return std::numeric_limits<T>::min();
}

template <typename T>
[[nodiscard]] constexpr T nan()
    requires std::is_floating_point_v<T>
{
    return std::numeric_limits<T>::quiet_NaN();
}

template <typename T>
[[nodiscard]] constexpr T inf()
    requires std::is_floating_point_v<T>
{
    return std::numeric_limits<T>::infinity();
}

/// Only bit x is set.
template <typename T>
[[nodiscard]] constexpr T bit(T x)
    requires std::is_integral_v<T>
{
    return static_cast<T>(1) << x;
}

enum class Axis : u8 { X, Y, Z, W };
}  // namespace mle

namespace fmt {
template <class T>
struct formatter<mle::vec2<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::vec2<T>& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}]", v.x, v.y);
    }
};

template <class T>
struct formatter<mle::vec3<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::vec3<T>& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}, {}]", v.x, v.y, v.z);
    }
};

template <class T>
struct formatter<mle::vec4<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::vec4<T>& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}, {}, {}]", v.x, v.y, v.z, v.w);
    }
};

template <>
struct formatter<mle::quat> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::quat& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}, {}, {}]", v.x, v.y, v.z, v.w);
    }
};

template <class T>
struct formatter<mle::mat2<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::mat2<T>& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}]", v[0], v[1]);
    }
};

template <class T>
struct formatter<mle::mat3<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::mat3<T>& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}, {}]", v[0], v[1], v[2]);
    }
};

template <class T>
struct formatter<mle::mat4<T>> : formatter<std::string> {
    template <typename FormatContext>
    constexpr auto format(const mle::mat4<T>& v, FormatContext& ctx) const {
        return format_to(ctx.out(), "[{}, {}, {}, {}]", v[0], v[1], v[2], v[3]);
    }
};
}  // namespace fmt
