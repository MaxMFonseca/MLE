#pragma once

#include <optional>
#include <span>
#include <vector>

#include "Letters.h"
#include "Spec.h"
#include "Stage.h"
#include "mle/assets/AssetHnd.h"
#include "mle/math/Types.h"
#include "mle/shaders/ui.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
class Image;
}

namespace mle::ui {
class Fonts;
class Images;

/// All that the render thread gets of the UI
struct Frame {
    u64 version = 0;   ///< Another number for each one
    vec2f size{0.0F};  ///< In pixels
    std::vector<UiQuad> quads{};
    std::vector<UiClip> clips{};
    std::vector<TextureHnd> pictures{};
    const Image* letters = nullptr;
};

/// Makes quads of what is on the stage.
///
/// Boxes begin and end at whole pixels, so their edges are sharp, and there is no gap between neighbours. Something in the world is left out, because
/// nobody can say yet where that is on the screen.
class Painting final {
  public:
    MLE_NO_COPY_MOVE(Painting)

    struct CreateInfo {
        const Tree* tree = nullptr;
        Fonts* fonts = nullptr;
        const Images* images = nullptr;
    };
    using CI = CreateInfo;

    explicit Painting(CI ci) :
        ci_(ci) {}

    struct Colors {
        u32 ring = WHITE;
        u32 scroll_bar = WHITE;
    };
    void setColors(const Colors& colors) { colors_ = colors; }

    /// Right after Stage::update(), because later the tree may be another one. pixels: in one unit
    void paint(std::span<const Stage::Part* const> parts, vec2f size, f32 pixels);

    /// Its pictures are for somebody who can load them.
    [[nodiscard]] Frame& frame() { return frame_; }
    [[nodiscard]] std::span<const u32> images() const { return images_; }  ///< UiQuad::picture is a place in here. They are numbers in Images.
    [[nodiscard]] Letters& letters() { return letters_; }

  private:
    void paintItem(const Stage::Item& item);
    void paintElement(const Stage::Item& item, UiQuad quad);
    void paintImage(const Node& node, f32 scale, UiQuad quad);
    void paintText(const Stage::Item& item, const UiQuad& base);
    /// All letters of a text in their own color, or in this one and so much wider
    void paintLetters(const Stage::Item& item, const UiQuad& base, std::optional<u32> color, f32 wider);
    void paintLetter(UiQuad quad, u16 face, u32 glyph, vec2f foot, f32 size);
    /// Nothing happens when nobody would see it.
    void add(const UiQuad& quad);
    [[nodiscard]] u32 pictureOf(u32 image);
    /// In whole pixels, and at least one large
    [[nodiscard]] vec4f snapped(const Box& box) const;
    /// Its number in the frame
    [[nodiscard]] u32 clipOf(u32 in_part) const { return in_part == 0 ? 0 : first_clip_ + in_part - 1; }

  private:
    CI ci_;
    Colors colors_{};
    Letters letters_;

    Frame frame_;
    std::vector<u32> images_;
    f32 pixels_ = 1.0F;   // In one unit
    u32 first_clip_ = 1;  // Of the part that is painted right now
};
}  // namespace mle::ui
