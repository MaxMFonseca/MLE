#pragma once

#include <array>
#include <memory>
#include <vector>

#include "CascadePictures.h"

namespace mle::light {
/// The indirect light of the engine, calculated on the CPU in the same passes as the shaders do it. Tests compare each of their results.
///
/// The passes are the small pictures, then one for each cascade, the farthest first, and then irradiance() for each pixel. A cascade does everything for
/// one probe at once: its rays walk over the small pictures, and then each of them takes what the next cascade has found farther away.
///
/// A ray stores what it finds as a few lights with a place, not as light from an angle. A probe that reads it sees these lights from its own position, so
/// their direction, their distance and what hides them are right again.
class Cascades final {
  public:
    struct Probe {
        vec3f pos{0.0F};
        vec3f normal{0.0F};
        vec2f place{0.0F};  ///< In the small pictures.
        f32 ground = 0.0F;  ///< World z of the ground below it. Stored heights begin there.
    };
    /// All lights in one slot of a ray.
    struct Light {
        vec3f energy{0.0F};  ///< Radiance times solid angle for one radian around the line to the camera, seen from the probe.
        vec2f at{0.0F};      ///< In the small pictures, from the probe.
        f32 height = 0.0F;   ///< World z.
        f32 spread = 0.0F;   ///< Standard deviation of their distances, in texels.
        bool flat = false;   ///< Glowing ground, seen from above. Stored as the sign of the spread.
    };
    /// Two directions next to each other.
    struct Ray {
        std::array<Light, cascades::SLOTS> lights;
        Light cover;         ///< What floating things hide of the sky, as a light that is taken away. energy.r is its solid angle.
        f32 height = 0.0F;   ///< World z of the horizon.
        f32 near = 0.0F;     ///< 1 / its distance in the small pictures. 0 when nothing is higher than the probe.
        vec3f ground{0.0F};  ///< Radiance of what is below the horizontal, without its emission.
    };
    /// The result of the pass for one cascade.
    struct Grid {
        std::vector<Probe> probes;                 ///< Row by row.
        std::vector<Ray> rays;                     ///< For each probe those with rising angles. Not of the first cascade.
        std::vector<std::array<vec4f, 3>> colors;  ///< Only of the first cascade, see ProbeLight.
    };

  public:
    MLE_NO_COPY_MOVE(Cascades)
    explicit Cascades(const cascades::Settings& settings);

    /// The inputs have to live as long as the results are used. Only the list of lights comes from the scene.
    void render(const Inputs& in, const Scene& scene);
    /// The normal may lean away from the surface, like one of a normal map.
    [[nodiscard]] vec3f irradiance(vec2u pixel, vec3f normal) const;

    // Only after render()
    [[nodiscard]] const CascadePictures& pictures() const { return *pictures_; }
    [[nodiscard]] const Grid& grid(u32 level) const { return grids_[level]; }

  private:
    void trace(u32 level);

  private:
    cascades::Settings settings_;
    const Inputs* in_ = nullptr;
    std::unique_ptr<CascadePictures> pictures_;
    std::vector<Grid> grids_;
};
}  // namespace mle::light
