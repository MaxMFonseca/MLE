#include "SunShadow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "mle/core/CVar.h"

namespace mle {
namespace {
CVar<u32> size_setting_{"gfx.shadow_size",
                        2048,
                        "Pixels on each side of the map with the shadows of the sun. More makes them sharper",
                        {.saved = true, .min = 256, .max = 8192, .choices = {"1024", "2048", "4096"}}};

/// What the camera sees between two heights: where the rays through the corners of the picture go in, and then where they come out. After that, what
/// it sees between the corners when these heights go up to the end of the distance there. Counted from the eye, so they are exactly the same after a
/// step to the side.
std::array<vec3f, 16> seenCorners(const ViewData& view, vec2f heights, f32 distance) {
    std::array<vec3f, 16> ret{};
    const bool inside = view.eye.z >= heights.x && view.eye.z <= heights.y;
    std::array<vec3f, 4> rays{};
    for (u32 i = 0; i < 4; ++i) {
        const vec4f corner{(i & 1U) != 0 ? 1.0F : -1.0F, (i & 2U) != 0 ? 1.0F : -1.0F, 0.0F, 1.0F};
        rays.at(i) = vec3f{view.view_proj_inv * corner};  // One unit in front of the camera
        const vec3f ray = rays.at(i);
        const auto reach = [&](f32 z) {
            const f32 t = (z - view.eye.z) / ray.z;
            return t >= 0.0F && t < distance ? t : distance;  // The last one also when it never gets there
        };
        const auto [first, last] = std::minmax({reach(heights.x), reach(heights.y)});
        ret.at(i) = ray * (inside ? 0.0F : first);
        ret.at(i + 4) = ray * (inside ? reach(ray.z > 0.0F ? heights.y : heights.x) : last);
    }
    usize next = 8;
    for (const auto [a, b] : {std::pair{0U, 1U}, std::pair{2U, 3U}, std::pair{0U, 2U}, std::pair{1U, 3U}}) {  // The sides of the picture
        const vec3f from = rays.at(a) * distance;
        const vec3f to = rays.at(b) * distance;
        for (const auto [height, corner] : {std::pair{heights.x, a}, std::pair{heights.y, b}}) {
            const f32 part = (height - view.eye.z - from.z) / (to.z - from.z);
            // Otherwise one that is there already. Each of them comes as often as the others, for the average.
            ret.at(next++) = part >= 0.0F && part <= 1.0F ? glm::mix(from, to, part) : ret.at(4 + corner);
        }
    }
    return ret;
}
}  // namespace

vec3f SunShadow::direction(vec3f sun_dir) {
    const f32 length = glm::length(sun_dir);
    return length > 0.0F && std::isfinite(length) ? sun_dir / length : vec3f{0.0F, 0.0F, 1.0F};
}

SunShadow SunShadow::fit(const ViewData& view, const CI& ci, u32 size) {
    const vec2f heights{std::min(ci.heights.x, ci.heights.y), std::max(ci.heights.x, ci.heights.y)};
    const vec3f dir = direction(ci.sun_dir);

    // A sphere, because its size stays the same when the camera turns around. Of those with a center on the way to the far end, the smallest one.
    const auto corners = seenCorners(view, heights, std::min(std::max(0.0F, ci.distance), 1e6F));  // In this order, because it can be no number.
    vec3f far_end{0.0F};
    for (usize i = 4; i < corners.size(); ++i) {
        far_end += corners.at(i) / as<f32>(corners.size() - 4);
    }
    constexpr u32 PLACES = 30;
    vec3f center{0.0F};
    f32 radius = inf<f32>();
    for (u32 i = 0; i <= PLACES; ++i) {
        const vec3f place = far_end * (1.5F * as<f32>(i) / as<f32>(PLACES));
        f32 around = 0.01F;
        for (const vec3f corner : corners) {
            around = std::max(around, glm::distance(corner, place));
        }
        if (around < radius) {
            radius = around;
            center = place;
        }
    }
    radius *= 1.0F + (2.0F * (SHADOW_RADIUS + 1.0F) / as<f32>(size));  // Space for the filter, and for the last step below
    // Only some sizes, or all pixels of the map would change with every small zoom.
    constexpr f32 STEPS = 8.0F;
    radius = std::exp2(std::ceil(std::log2(radius) * STEPS) / STEPS);

    // Two axes across the direction of the sun that never jump while it moves over the sky (Duff et al., Building an Orthonormal Basis, Revisited)
    const f32 sign = std::copysign(1.0F, dir.z);
    const f32 a = -1.0F / (sign + dir.z);
    const f32 b = dir.x * dir.y * a;
    const mat3f axes{vec3f{1.0F + (sign * dir.x * dir.x * a), sign * b, -sign * dir.x}, vec3f{b, sign + (dir.y * dir.y * a), -dir.y}, dir};

    SunShadow ret{};
    ret.pixel = 2.0F * radius / as<f32>(size);
    const vec3f place = glm::round(glm::transpose(axes) * (view.eye + center) / ret.pixel) * ret.pixel;  // Along the axes, in whole pixels
    // As far as something can be that throws a shadow on this: at the highest z above the lower end of the sphere.
    const f32 across = std::sqrt(std::max(1.0F - (dir.z * dir.z), 0.0F));
    const f32 to_top = (heights.y - (axes * place).z + (radius * across)) / std::max(dir.z, 0.01F);
    const f32 depth = std::max(to_top, 0.0F) + radius;

    ret.view_proj = mat4f{0.0F};
    for (i32 i = 0; i < 3; ++i) {
        ret.view_proj[i] = {axes[0][i] / radius, -axes[1][i] / radius, axes[2][i] / depth, 0.0F};
    }
    ret.view_proj[3] = {-place.x / radius, place.y / radius, (radius - place.z) / depth, 1.0F};
    return ret;
}

SunShadow::SunShadow(Graph& g, const ViewData& view, const CI& ci) {
    const u32 size = size_setting_.get();
    *this = fit(view, ci, size);
    map = g.image("SunShadow", {.format = Fmt::D32F, .extent = {size, size}});
}
}  // namespace mle
