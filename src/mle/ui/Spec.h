#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "Text.h"
#include "mle/math/Types.h"
#include "mle/utils/Flags.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

// What the table of an element says, with the defaults for everything that it does not say. Two of them are compared to find out what is
// different. A length is a number of units: one unit is a pixel on a screen of 1920 x 1080. Arrays with two values have them for x and y.

namespace mle::ui {
/// More than any screen has, and still exact enough to calculate with
constexpr f32 MAX_LENGTH = 1'000'000.0F;

struct Size {
    enum class Kind : u8 {
        FIT,    ///< What the content needs
        UNITS,  ///< `value`
        SHARE,  ///< `value` times the size of the parent
        REST,   ///< What the others leave
    };
    f32 value = 0.0F;
    Kind kind = Kind::FIT;

    bool operator==(const Size&) const = default;
};

/// Lengths at the sides of a box
struct Sides {
    vec2f start{0.0F};  ///< Left and top
    vec2f end{0.0F};    ///< Right and bottom

    bool operator==(const Sides&) const = default;
};

/// Where an element is. The nine first ones are the words of `align` too.
enum class At : u8 {
    TOP_LEFT,
    TOP,
    TOP_RIGHT,
    LEFT,
    CENTER,
    RIGHT,
    BOTTOM_LEFT,
    BOTTOM,
    BOTTOM_RIGHT,
    FILL,
    ABOVE,
    BELOW,
    LEFT_OF,
    RIGHT_OF,
    CURSOR,
    POINT,  ///< Its middle lies at Place::point.
    CELL,   ///< Of a grid, see Place::cell
    WORLD,  ///< Its lower middle lies at Place::world. A `scale` keeps its middle where it is.
    FLOW,   ///< Behind its siblings. All others stand alone: nothing around them changes because of them.
};
enum class Dir : u8 { COLUMN, ROW };
enum class Scroll : u8 { X, Y, FREE, NONE };
enum class ImageFit : u8 { STRETCH, CONTAIN, COVER };
enum class Side : u8 { LEFT, RIGHT, TOP, BOTTOM, CLOCK };

/// The keys of the layout. When one of them has another value, the element is laid out again.
struct Place {
    std::array<Size, 2> size{};
    std::array<Size, 2> point{};
    vec2f min{0.0F};
    vec2f max{MAX_LENGTH};
    Sides padding{};
    vec3f world{0.0F};
    f32 aspect = 0.0F;  ///< 0: not given
    f32 gap = 0.0F;
    f32 font_size = 0.0F;                 ///< 0: the one of the parent
    u16 font = 0;                         ///< Its number in Fonts, 0: the one of the parent
    u16 columns = 0;                      ///< 0: no grid
    u16 max_lines = 0;                    ///< 0: as many as the text has
    std::array<u16, 4> cell{1, 1, 1, 1};  ///< Column, row, how many columns, how many rows
    At at = At::FLOW;
    At align = At::TOP_LEFT;
    Dir dir = Dir::COLUMN;
    Scroll scroll = Scroll::NONE;
    bool wrap = false;
    bool bold = false;  ///< Or when the parent is
    bool modal = false;

    bool operator==(const Place&) const = default;
};

MLE_FLAGS_BEGIN(LookKey, u16)
MLE_FLAG(LookKey, BACKGROUND)
MLE_FLAG(LookKey, COLOR)
MLE_FLAG(LookKey, TINT)
MLE_FLAG(LookKey, BORDER)
MLE_FLAG(LookKey, BORDER_COLOR)
MLE_FLAG(LookKey, RADIUS)
MLE_FLAG(LookKey, SHADOW)
MLE_FLAG(LookKey, OUTLINE)
MLE_FLAG(LookKey, OUTLINE_COLOR)
MLE_FLAG(LookKey, OPACITY)
MLE_FLAG(LookKey, SCALE)
MLE_FLAG(LookKey, X)
MLE_FLAG(LookKey, Y)
MLE_FLAG(LookKey, FILLED)
MLE_FLAGS_END(LookKey);

constexpr u32 WHITE = 0xFFFFFFFFU;
constexpr u32 BLACK = 0xFF000000U;

/// The keys that states and movements can change too. They never change the layout. A color is R, G, B, A in memory.
struct Look {
    std::array<u32, 4> background{};  ///< Top left, top right, bottom left, bottom right
    u32 color = WHITE;
    u32 tint = WHITE;
    u32 border_color = WHITE;
    u32 outline_color = BLACK;
    f32 border = 0.0F;
    f32 radius = 0.0F;
    f32 shadow = 0.0F;
    f32 outline = 0.0F;
    f32 opacity = 1.0F;
    f32 scale = 1.0F;
    vec2f shift{0.0F};  ///< The keys x and y
    f32 filled = 1.0F;
    LookKeyFlags given{};  ///< What the table has. Everything else is a default.

    bool operator==(const Look&) const = default;
};

/// A look that comes and goes
struct Change {
    enum class When : u8 { HOVER, PRESSED, ENTER, EXIT, FLASH, LOOP };
    When when = When::HOVER;
    Look look{};
    f32 time = 0.2F;
    u64 on = 0;  ///< Of a flash: another number for another value

    bool operator==(const Change&) const = default;
};

/// Keys whose values stay in Lua. C++ only knows that they are there.
MLE_FLAGS_BEGIN(Handler, u16)
MLE_FLAG(Handler, ON_CLICK)
MLE_FLAG(Handler, ON_RIGHT_CLICK)
MLE_FLAG(Handler, ON_HOVER)
MLE_FLAG(Handler, ON_SLIDE)
MLE_FLAG(Handler, ON_CHANGE)
MLE_FLAG(Handler, ON_ACTION)
MLE_FLAG(Handler, ON_BACK)
MLE_FLAG(Handler, ON_OUTSIDE)
MLE_FLAG(Handler, ON_TYPED)
MLE_FLAG(Handler, TOOLTIP)
MLE_FLAG(Handler, DRAG)
MLE_FLAG(Handler, DROP)
MLE_FLAG(Handler, ACCEPTS)
MLE_FLAG(Handler, ON_DROP)
MLE_FLAGS_END(Handler);

struct Spec {
    Place place{};
    Look look{};
    std::vector<Change> changes{};  ///< At most one for each Change::When, in this order

    std::string text{};             ///< As the table has it, with marks
    std::vector<Letter> letters{};  ///< What is seen of it
    bool is_field = false;
    f32 typed = 0.0F;

    u32 image = 0;  ///< Its number in Images, 0: none
    ImageFit image_fit = ImageFit::STRETCH;
    std::array<bool, 2> flip{};
    vec4f crop{0.0F};  ///< x, y, width and height in pixels of the picture, a width of 0: all of it
    Sides slice{};
    std::array<vec2f, 4> line{};
    u8 line_points = 0;  ///< 0, 2 or 4
    f32 thickness = 1.0F;
    std::string view{};
    Side filled_from = Side::LEFT;

    u64 scroll_reset = 0;  ///< Another number for another value
    vec2f zoom{1.0F};      ///< The least and the most
    f32 transition = 0.0F;
    f32 glide = 0.0F;

    HandlerFlags handlers{};
    std::optional<vec2f> grab{};
    std::optional<u32> modal_color{};
    bool first = false;
    bool disabled = false;

    bool operator==(const Spec&) const = default;

    /// The player can point at it.
    [[nodiscard]] bool isControl() const {
        using enum HandlerFlagBits;
        return is_field || handlers.any(ON_CLICK | ON_RIGHT_CLICK | ON_SLIDE | ON_HOVER | TOOLTIP | DRAG);
    }
};
}  // namespace mle::ui
