#pragma once

#include <vector>

#include "CascadeSlice.h"
#include "Cascades.h"

namespace mle::light {
/// The work of one probe of a cascade. On the graphics card this is one group of threads, or a part of one, with one thread for two directions.
/// There all threads wait after march(), because lights are hidden by what the rays next to them have found.
class CascadeProbe final {
  public:
    /// next: the result of the cascade after this one, or null for the last one.
    CascadeProbe(const Inputs& in, const CascadePictures& pictures, u32 level, const Cascades::Grid* next);

    /// Everything for the probe at a texel.
    void trace(vec2u texel);

    [[nodiscard]] const Cascades::Probe& probe() const { return probe_; }
    [[nodiscard]] Cascades::Ray ray(u32 index) const;                                     ///< The average of the directions 2 * index and the one after it.
    [[nodiscard]] const std::array<vec4f, 3>& colors() const { return light_.colors(); }  ///< Only for the first cascade.

  private:
    using Probe = Cascades::Probe;
    using Light = Cascades::Light;
    using Ray = Cascades::Ray;

    /// Adds up lights. All but the energy is multiplied with weights.
    struct LightSum {
        vec3f energy{0.0F};
        vec2f at{0.0F};
        f32 height = 0.0F;
        f32 squares = 0.0F;  // Of the distances, with the spread
        f32 flat = 0.0F;
        f32 weight = 0.0F;
        f32 distance = 0.0F;

        void add(const Light& light);
        void add(const LightSum& other);
        [[nodiscard]] Light average(f32 ground) const;
    };
    /// What one ray finds before it is stored.
    struct Found {
        std::array<LightSum, cascades::SLOTS> lights;
        LightSum cover;
        Blocked blocked;  // Until the ramp, after which the next cascade knows everything
        vec3f ground{0.0F};
        f32 ground_all = 0.0F;   // Sine of the angle below the horizontal where its own part of the ground begins
        f32 ground_rest = 0.0F;  // And where it ends. The next cascade has the rest
        f32 hidden = 0.0F;       // Part of the sky below the horizon
        f32 near = 0.0F;
    };
    /// One step of a ray.
    struct Step {
        f32 u = 0.0F;  // Distance from the probe
        f32 length = 0.0F;
        vec2f at{0.0F};   // Place in the small pictures
        vec2u texel{0U};  // What it looks at. Long steps are as wide as several texels
        vec3f ray{0.0F};
        f32 inv_depth = 0.0F;
        f32 z = 0.0F;  // World z of the surface
    };
    /// The last thing that a ray has seen.
    struct Last {
        bool any = false;
        vec2u texel{0U};
        f32 top = 0.0F;  // World z
        f32 bottom = -inf<f32>();
    };
    /// The two rays next to a direction.
    struct Between {
        u32 first = 0;
        u32 second = 0;
        f32 part = 0.0F;  // Of the second one
        f32 a = 0.0F;     // Distance from the line to the camera
        f32 c = 0.0F;
    };
    /// The probes of the next cascade around this one.
    struct Around {
        std::array<usize, 4> probes{};
        std::array<f32, 4> weights{};
    };

  private:
    void march(u32 d);
    void addAir(const Slice& s, const Blocked& blocked, f32 u, f32 area, f32 length, Found& found);
    void addGround(const Slice& s, const Step& step, Found& found) const;
    /// What the texel of a step covers. Its light is added to what was found.
    [[nodiscard]] Blocked::Part addSurface(const Slice& s, const Step& step, const Last& last, const Blocked& blocked, bool handed_over, Found& found);
    void addSurfaceLight(const Slice& s, const Step& step, const Blocked& blocked, f32 back, vec2f ends, bool handed_over, Found& found);
    void addOutside();
    void findAround();
    void mergeLights(u32 d);
    void mergeLight(u32 d, const Probe& from, const Light& light, bool cover, f32 weight);
    void mergeSky(u32 d);
    void addCover(const Slice& s, const Blocked::Part& part, f32 horizon, Found& found) const;

    void addLight(Found& found, const Light& light, f32 tangent, f32 distance) const { found.lights[slotOf(level_, tangent, distance)].add(light); }
    [[nodiscard]] Slice slice(f32 direction) const;
    [[nodiscard]] Between between(vec3f v) const;
    [[nodiscard]] vec3f atHeight(vec2f place, f32 z) const;  // What is seen there in some height
    [[nodiscard]] f32 groundBelow(vec3f pos) const;

  private:
    const Inputs& in_;
    const CascadePictures& pictures_;
    const cascades::Level& level_;
    const cascades::Level* next_level_ = nullptr;
    const Cascades::Grid* next_ = nullptr;
    bool first_;  // The first cascade adds light directly to the probe
    f32 width_;   // Of one direction, in radians
    vec3f eye_;

    Probe probe_;
    f32 depth_ = 1.0F;
    std::vector<Slice> slices_;
    std::vector<Found> found_;
    Around around_;
    ProbeLight light_;
};
}  // namespace mle::light
