#pragma once

#include "Asset.h"

namespace mle {
/// A picture on the card, with all its mips.
class Texture final : public Asset {
  public:
    static constexpr auto KIND = cook::Kind::TEXTURE;

    Texture(assets::FrontHnd front, const cook::Part& part) :
        Asset(std::move(front), part) {}

    // Facts. While a picture is loading, they are only known after Assets::prepare(). Until then they are those of the stand-in.

    [[nodiscard]] vec2u size() const { return facts<cook::TextureInfo>().size(0); }
    [[nodiscard]] const cook::TextureInfo& info() const { return facts<cook::TextureInfo>(); }

    // For drawing, on the render thread

    /// The number for shaders
    [[nodiscard]] TexId tex() const { return image().tex(); }
    /// It may be smaller than size() when the memory of the card is full.
    [[nodiscard]] const Image& image() const {
        markDrawn();
        return *image_;
    }

  private:
    friend class Material;

    void show() override;

    const Image* image_ = nullptr;
};
}  // namespace mle
