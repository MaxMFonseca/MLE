#pragma once

#include <algorithm>
#include <array>

#include "View.h"

namespace mle::light {
// The half plane of one ray: everything that is seen above its line in the picture. A direction in it is the cotangent c of the angle to the camera,
// from endless (to the camera) to -endless (away from it).
[[nodiscard]] f32 cosOf(f32 c);
[[nodiscard]] f32 sinOf(f32 c);
[[nodiscard]] f32 angleOf(f32 c);

/// How graphics cards store numbers with 16 bits, and colors with 11, 11 and 10.
[[nodiscard]] f32 halfFloat(f32 v);
[[nodiscard]] vec3f packedColor(vec3f v);
/// Red + green + blue.
[[nodiscard]] f32 brightness(vec3f v);

/// What blocks light in one half plane: everything below the horizon, and up to two parts that float over it.
class Blocked final {
  public:
    struct Part {
        f32 from = inf<f32>();
        f32 to = inf<f32>();
        f32 near = 0.0F;  ///< 1 / distance of its upper end from the line to the camera.
    };

    /// Everything between two directions. What floats becomes one part when there are too many.
    void add(const Part& part);

    [[nodiscard]] f32 horizon() const { return horizon_; }
    [[nodiscard]] f32 near() const { return near_; }  ///< 1 / distance of the horizon, like that of a part.
    /// Those that don't exist are at inf.
    [[nodiscard]] const std::array<Part, 2>& floating() const { return floating_; }

    /// Calls fn(from, to) for the open parts of a range, from below.
    template <typename F>
    void open(f32 lo, f32 hi, const F& fn) const {
        lo = std::max(lo, horizon_);
        const bool swap = floating_[1].from < floating_[0].from;
        for (const usize i : {swap ? 1U : 0U, swap ? 0U : 1U}) {
            const Part& part = floating_[i];
            if (part.from < hi && part.to > lo) {
                if (part.from > lo) {
                    fn(lo, part.from);
                }
                lo = part.to;
            }
        }
        if (lo < hi) {
            fn(lo, hi);
        }
    }
    /// How much of a range is open, from 0 to 1.
    [[nodiscard]] f32 openShare(f32 lo, f32 hi) const;

  private:
    void raise(const Part& part);

  private:
    f32 horizon_ = -inf<f32>();
    f32 near_ = 0.0F;
    std::array<Part, 2> floating_;
};

/// Where things are in the half plane of one ray, seen from its probe. Lengths in the picture are texels.
struct Slice {
    vec3f to_camera{0.0F};
    vec3f side{0.0F};      ///< Length 1, at a right angle to it. c is up / side.
    vec2f move{0.0F};      ///< In the picture, for one texel.
    vec3f ray{0.0F};       ///< Through the probe. Its part along the view direction is 1.
    vec3f ray_step{0.0F};  ///< Its change for one texel.
    f32 to_side = 0.0F;    ///< The part of it along `side`.
    f32 near_eye = 0.0F;   ///< 1 / depth of the probe.
    f32 scale = 0.0F;
    f32 offset = 0.0F;
    f32 level = 0.0F;  ///< c of the horizontal plane through the probe.

    /// Turn: the angle around the line to the camera, 0 to 1.
    Slice(const View& view, vec3f pos, vec3f ray_through, f32 depth, f32 turn, f32 texel);

    /// c of what is seen at a place of the picture in some depth.
    [[nodiscard]] f32 at(f32 texels, f32 inv_depth) const { return (scale * (inv_depth - near_eye) / texels) + offset; }
    /// World height above the probe of what is seen at a place of the picture under some c.
    [[nodiscard]] f32 heightAt(f32 texels, f32 c) const;
    /// Where in the picture something is seen, in texels from the probe. near: 1 / its distance from the line to the camera.
    [[nodiscard]] f32 texelsTo(f32 near, f32 c) const;
};

/// The light of one probe of the first cascade: for each color a vector and a number. A surface gets dot(vector, normal) + number.
class ProbeLight final {
  public:
    /// width: the angle in radians that one direction stands for.
    ProbeLight(vec3f normal, f32 width) :
        normal_(normal),
        width_(width) {}

    /// Light from one direction of length 1. energy: radiance times solid angle for one radian around the line to the camera.
    void add(vec3f energy, vec3f dir);
    /// The same radiance between two directions of a slice.
    void addRange(const Slice& s, f32 lo, f32 hi, vec3f radiance);

    [[nodiscard]] const std::array<vec4f, 3>& colors() const { return colors_; }

  private:
    void add(vec3f energy, vec3f dir, f32 more);

  private:
    vec3f normal_;
    f32 width_;
    std::array<vec4f, 3> colors_{};
};
}  // namespace mle::light
