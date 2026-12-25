#pragma once

#include <vector>

#include "kit/light/Inputs.h"
#include "mle/lighting/RadianceCascades.h"

namespace mle::light {
/// The pictures of a scene on the card, as a renderer would draw them.
class CardInputs final {
  public:
    /// Between frames. They are uploaded when Gpu::waitUploads() is over and the next frame has begun.
    CardInputs(const Inputs& in, const Scene& scene);

    /// Has to live until the graph has run.
    [[nodiscard]] RadianceCascades::In import(Graph& g) const;

  private:
    ViewData view_;
    f32 distance_;
    vec2i ground_moved_;
    vec3f sun_dir_;
    vec3f sky_;
    vec3f far_ground_;
    std::vector<GlowingLight> lights_;
    ImageHnd depth_;
    ImageHnd ground_depth_;
    ImageHnd normal_;
    ImageHnd emission_;
    ImageHnd extra_;
    ImageHnd source_;
    ImageHnd media_;
    ImageHnd media_shape_;
};

/// Two numbers from 0 to 1, as the G-buffer has them, and back. So the CPU can use a normal that is just as exact.
[[nodiscard]] vec2f packedNormal(vec3f normal);
[[nodiscard]] vec3f unpackedNormal(vec2f packed);
}  // namespace mle::light
