#pragma once

#include <optional>
#include <span>
#include <vector>

#include "Letters.h"
#include "Spec.h"
#include "Stage.h"
#include "mle/assets/AssetHnd.h"
#include "mle/math/Camera.h"
#include "mle/math/Types.h"
#include "mle/scene/Moving.h"
#include "mle/shaders/ui.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
class Image;
}

namespace mle::ui {
class Field;
class Fonts;
class Images;

/// The widest outline that letters of this size can have, both in pixels
[[nodiscard]] f32 mostOutline(f32 size);

/// Quads that stand at a place in the world
struct FramePlace {
    Moving<vec3f> at{};
    vec2f from{0.0F};  ///< This point of their pixels lies there.

    /// So many pixels they are moved in the picture. Far away when it is behind the camera. While nothing moves it is a whole number, so that edges
    /// are sharp.
    [[nodiscard]] vec2f shift(const Moving<Camera>& camera, f32 alpha, vec2f size) const;
};

/// All that the render thread gets of the UI
struct Frame {
    u64 version = 0;   ///< Another number for each one
    vec2f size{0.0F};  ///< In pixels
    std::vector<UiQuad> quads{};
    std::vector<UiClip> clips{};
    std::vector<TextureHnd> pictures{};
    std::vector<FramePlace> places{};  ///< UiQuad::place is one more than a place in here.
    const Image* letters = nullptr;
};

/// Makes quads of what is on the stage.
///
/// Boxes begin and end at whole pixels, so their edges are sharp, and there is no gap between neighbours. Something in the world
/// gets its place on the render thread, because only the camera of a picture knows where that is.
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
    /// The one in which the player writes. Its element shows a caret, and what is selected.
    void setField(const Field* field) { field_ = field; }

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
    void paintLine(const Stage::Item& item, UiQuad quad);
    void paintField(const Stage::Item& item, const UiQuad& base);
    void paintText(const Stage::Item& item, const UiQuad& base);
    /// All letters of a text in their own color, or in this one and so much wider
    void paintLetters(const Stage::Item& item, const UiQuad& base, std::optional<u32> color, f32 wider);
    void paintLetter(UiQuad quad, u16 face, u32 glyph, vec2f foot, f32 size);
    /// Nothing happens when nobody would see it.
    void add(const UiQuad& quad);
    [[nodiscard]] u32 pictureOf(u32 image);
    /// In whole pixels, and at least one large
    [[nodiscard]] vec4f snapped(const Box& box) const;
    /// The number of a place in the world, see UiQuad::place
    [[nodiscard]] u32 placeOf(u32 node);
    /// Its number in the frame
    [[nodiscard]] u32 clipOf(u32 in_part) const { return in_part == 0 ? 0 : first_clip_ + in_part - 1; }

  private:
    CI ci_;
    Colors colors_{};
    const Field* field_ = nullptr;
    Letters letters_;

    Frame frame_;
    std::vector<u32> images_;
    std::vector<u32> place_nodes_;  // Elements, one for each of the places
    f32 pixels_ = 1.0F;   // In one unit
    u32 first_clip_ = 1;  // Of the part that is painted right now
};
}  // namespace mle::ui
