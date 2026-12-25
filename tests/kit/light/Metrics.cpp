#include "Metrics.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/gtx/component_wise.hpp>
#include <vector>

#include "mle/core/Assert.h"
#include "mle/utils/Utils.h"

namespace mle::light {
namespace {
/// A result that is not a number must not get lost in a sum or a sort.
f32 finite(f32 error) {
    return std::isfinite(error) ? error : inf<f32>();
}
}  // namespace

f32 darkFloor(std::span<const vec3f> truth) {
    f64 sum = 0.0;
    for (const vec3f& light : truth) {
        sum += glm::compAdd(light);
    }
    return as<f32>(0.1 * sum / as<f64>(std::max<usize>(1, truth.size())));
}

Errors compare(std::span<const vec3f> results, std::span<const vec3f> truth) {
    MLE_CHECK(!truth.empty() && results.size() == truth.size(), "{} results for {} places", results.size(), truth.size());
    const f32 floor = std::max(darkFloor(truth), 1e-12F);
    std::vector<f32> errors;
    errors.reserve(truth.size());
    f64 sum = 0.0;
    f64 bias = 0.0;
    for (usize i = 0; i < truth.size(); ++i) {
        const vec3f difference = results[i] - truth[i];
        const f32 scale = 1.0F / std::max(floor, glm::compAdd(truth[i]));
        errors.push_back(finite(glm::compAdd(glm::abs(difference)) * scale));
        sum += errors.back();
        bias += glm::compAdd(difference) * scale;
    }
    const auto p99 = errors.begin() + as<isize>((errors.size() - 1) * 99 / 100);
    std::ranges::nth_element(errors, p99);
    const f64 count = as<f64>(errors.size());
    return {.mean = as<f32>(sum / count), .p99 = *p99, .bias = as<f32>(bias / count)};
}

f32 leak(std::span<const vec3f> results, std::span<const vec3f> truth, std::span<const vec3f> kept_out) {
    MLE_CHECK(results.size() == truth.size() && kept_out.size() == truth.size(), "{} results, {} places, {} shadows", results.size(), truth.size(),
              kept_out.size());
    f64 too_much = 0.0;
    f64 all = 0.0;
    for (usize i = 0; i < truth.size(); ++i) {
        const f32 light = glm::compAdd(truth[i]);
        if (const f32 kept = glm::compAdd(kept_out[i]); kept > light) {
            too_much += finite(std::max(0.0F, glm::compAdd(results[i]) - light));
            all += kept;
        }
    }
    return as<f32>(too_much / all);
}

vec3f irradianceAt(const Inputs& in, const Place& place, const std::function<vec3f(vec2u)>& at_pixel) {
    const vec2f px = vec2f{in.view.project(place.pos)} - 0.5F;
    const vec2i first{glm::floor(px)};
    const vec2f part = px - vec2f{first};
    vec3f sum{0.0F};
    f32 weights = 0.0F;
    for (const vec2i corner : {vec2i{0, 0}, vec2i{1, 0}, vec2i{0, 1}, vec2i{1, 1}}) {
        const vec2u pixel{glm::clamp(first + corner, vec2i{0}, vec2i{in.view.extent()} - 1)};
        constexpr f32 SAME_PLANE = 0.05F;
        const bool same = std::abs(glm::dot(place.normal, in.position(pixel) - place.pos)) < SAME_PLANE && glm::dot(place.normal, in.normal[pixel]) > 0.8F;
        const vec2f near = 1.0F - glm::abs(vec2f{corner} - part);
        const f32 weight = near.x * near.y * (same ? 1.0F : 0.0F);
        if (weight > 0.0F) {
            sum += weight * at_pixel(pixel);
            weights += weight;
        }
    }
    if (weights > 0.0F) {
        return sum / weights;
    }
    return at_pixel(vec2u{glm::clamp(vec2i{glm::round(px)}, vec2i{0}, vec2i{in.view.extent()} - 1)});
}
}  // namespace mle::light
