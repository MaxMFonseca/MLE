#pragma once

#include <vector>

#include "Inputs.h"
#include "mle/lighting/CascadeMath.h"

namespace mle::light {
/// The small pictures that all cascades read, with numbers as exact as on the graphics card.
class CascadePictures final {
  public:
    /// 1 / depth is linear in the picture for a flat thing. Without that of a flat floor half floats are exact enough.
    struct Solid {
        f32 inv_depth = 0.0F;  ///< 1 / depth in the middle of the texel, minus floorInv() * ray.z.
        vec2f slope{0.0F};     ///< Its change for one texel.
        f32 thick = 0.0F;      ///< World z down to its lower side. Endless when it stands on the ground.
    };
    struct Surface {
        vec3f source{0.0F};    ///< All light that it sends to the side that the camera sees.
        vec3f emission{0.0F};  ///< The part that it sends to all sides.
        vec3f normal{0.0F};
        bool ground = false;
    };
    /// Glowing air. All but the light is multiplied with the brightness.
    struct Air {
        vec3f light{0.0F};
        f32 height = 0.0F;  ///< World z / AIR_UNITS.
        f32 half = 0.0F;    ///< Half its vertical size / AIR_UNITS.
        vec2f at{0.0F};     ///< Place in the picture, from its middle / AIR_TEXELS.

        void add(f32 weight, const Air& more);
        /// Colors have few bits. The rest is multiplied with the brightness that is left, otherwise places would move by some texels.
        void pack();
    };
    /// A light that is outside of the picture, or the part of it that is.
    struct Outside {
        vec3f intensity{0.0F};
        vec3f center{0.0F};
        vec2f place{0.0F};  ///< In the small pictures.
        f32 half = 0.0F;    ///< Half its vertical size.
    };

  public:
    /// The inputs have to live as long as this. Only the list of lights comes from the scene.
    CascadePictures(const Inputs& in, const Scene& scene, const cascades::Layout& layout);

    [[nodiscard]] const cascades::Layout& layout() const { return layout_; }
    [[nodiscard]] const Picture<Solid>& solid() const { return solid_; }
    [[nodiscard]] const Picture<Surface>& surface() const { return surface_; }
    [[nodiscard]] const Picture<Air>& air(u32 mip) const { return air_[mip]; }
    [[nodiscard]] const std::vector<Outside>& outside() const { return outside_; }

    /// 1 / depth of a flat floor is this * ray.z.
    [[nodiscard]] f32 floorInv() const { return floor_inv_; }
    [[nodiscard]] f32 texelSize() const { return texel_size_; }  ///< World units in the middle of the picture.
    [[nodiscard]] bool contains(vec2f at) const { return at.x >= 0.0F && at.y >= 0.0F && at.x < as<f32>(layout_.size.x) && at.y < as<f32>(layout_.size.y); }
    /// Like View::ray(), for a place in the small pictures.
    [[nodiscard]] vec3f ray(vec2f at) const { return in_.view.ray(layout_.toPixels(at)); }
    [[nodiscard]] vec2u pixelOf(vec2u texel) const { return layout_.pixelOf(texel, vec2u{layout_.texel / 2U}, in_.view.extent()); }
    /// What the surface in a texel has at another place: 1 / depth.
    [[nodiscard]] f32 invDepth(vec2u texel, vec2f at, f32 ray_z) const;
    /// One bilinear sample. It is black outside.
    [[nodiscard]] Air airAt(vec2f at, u32 mip) const;
    /// The surface itself, without the small bumps that a normal map adds. From the depth of the pixels around it.
    [[nodiscard]] vec3f flatNormal(const Picture<f32>& depth, vec2u pixel) const;

  private:
    void makeSurface(vec2u texel);
    void makeFarEdge(vec2u texel);
    void makeAir(vec2u texel);
    void cutAir(vec2u texel, Air& air) const;
    void halve();
    void findOutside(const Scene& scene);

  private:
    const Inputs& in_;
    cascades::Layout layout_;
    f32 floor_inv_;
    f32 texel_size_;
    Picture<Solid> solid_;
    Picture<Surface> surface_;
    std::vector<Picture<Air>> air_;
    std::vector<Outside> outside_;
};
}  // namespace mle::light
