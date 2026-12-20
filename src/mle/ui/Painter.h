#pragma once

#include <string_view>
#include <vector>

#include "Fonts.h"
#include "Letters.h"
#include "Painting.h"
#include "mle/math/Types.h"
#include "mle/scene/Moving.h"
#include "mle/utils/Color.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle::ui {
/// Draws hundreds of small things over the world, below all screens: health, names, numbers that fly up. Without Lua, and anew for every packet, so
/// Layer::draw() calls it. It needs the camera of a SceneView in the same packet.
///
/// auto& painter = UI::i().painter();
/// painter.at(monster.head).bar({40, 5}, monster.health, {.color = UI::i().color("red400")});
/// painter.at(monster.head, {0, -14}).text("37", {.size = 18});
///
/// All lengths are units of the UI, so they do not get smaller in the distance. Things lie on each other in the order of the calls.
class Painter final {
  public:
    MLE_NO_COPY_MOVE(Painter)

    struct BoxLook {
        Color color = Color::WHITE;
        f32 radius = 0.0F;
        f32 border = 0.0F;  ///< Inside of it
        Color border_color = Color::BLACK;
        f32 opacity = 1.0F;
    };
    struct BarLook {
        Color color = Color::WHITE;
        Color back{0.0F, 0.0F, 0.0F, 0.7F};  ///< All around it too, one unit wide
        f32 radius = 1.0F;
        f32 opacity = 1.0F;
    };
    struct TextLook {
        f32 size = 18.0F;
        Color color = Color::WHITE;
        f32 outline = 1.5F;
        Color outline_color = Color::BLACK;
        bool bold = false;
        f32 opacity = 1.0F;
    };

    /// letters: where the letters come from. Without it there is no text.
    explicit Painter(Fonts& fonts, Letters* letters) :
        fonts_(&fonts),
        letters_(letters) {}

    /// The middle of what comes next is at this place of the world, or beside it: `beside` goes to the right and downwards on the screen.
    /// Nothing that is behind the camera is seen.
    Painter& at(const Moving<vec3f>& place, vec2f beside = {});

    Painter& box(vec2f size, const BoxLook& look);
    /// filled: 0 to 1, from the left
    Painter& bar(vec2f size, f32 filled, const BarLook& look);
    /// One line. Marks do not count in it.
    Painter& text(std::string_view text, const TextLook& look);

    // For UI

    void setFont(u16 font) { font_ = font; }
    /// size: of the window in pixels. pixels: in a unit
    void setScreen(vec2f size, f32 pixels);
    [[nodiscard]] Frame& frame() { return frame_; }
    /// The next packet begins.
    void clear();

  private:
    void add(UiQuad quad, const Color& color, f32 opacity);

  private:
    struct Glyph {
        const Letters::Place* place = nullptr;  // None for a space
        f32 x = 0.0F;                           // For a size of 1
    };

    Fonts* fonts_;
    Letters* letters_;
    u16 font_ = 0;
    Frame frame_;
    f32 pixels_ = 1.0F;
    vec2f beside_{0.0F};  // In pixels
    std::vector<Glyph> glyphs_;
};
}  // namespace mle::ui
