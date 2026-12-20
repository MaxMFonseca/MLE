#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "LampTiles.h"
#include "mle/graph/Graph.h"

namespace mle {
/// The shadow maps of all lamps with Lamp::shadow: what each of them sees, on the six sides of a cube. They stay from picture to picture, and a side is only
/// drawn again when something has changed in it. Whoever knows the things of the world draws them, and Lights reads them.
///
/// shadows_.begin(g, lamps, view);
/// for (const auto& side : shadows_.sides()) {
///     const u64 things = ...;  // A number for everything in Frustum{side.view_proj} up to side.lamp.reach. Any change there makes it another one.
///     if (shadows_.change(side, things)) {
///         g.graphics("LampShadow", side.layer).depth(side.map, Clear{}).run([=, this](Pass& p) { ... });
///     }
/// }
///
/// Draw with .depth_clamp = true, without a bias, and both sides of each triangle. When there are more such lamps than gfx.lamp_shadows, those that matter
/// least shine through everything. A lamp keeps its shadow until another one matters a lot more, because the light of a fire changes all the time, and then
/// the shadow goes little by little. Settings: gfx.lamp_shadows, gfx.lamp_shadow_size. Render thread.
class LampShadows final {
  public:
    MLE_NO_COPY_MOVE(LampShadows)

    /// Things that nobody can tell apart from those of the last picture, like somebody who moves: the side is drawn each time.
    static constexpr u64 ALWAYS = 0;
    static constexpr u32 SIDES = 6;

    struct Side {
        Lamp lamp;              ///< What is farther away than its reach gets no light.
        u32 layer = 0;          ///< Different for all of them
        GraphImage map{};       ///< To draw into
        mat4f view_proj{1.0F};  ///< From the world to the map. Depth is 1 at LAMP_NEAR and 0 far away.
    };

    LampShadows() = default;
    ~LampShadows() = default;

    /// For each picture, before everything else. `dt`: seconds since the last one, also while the game stands still
    void begin(Graph& g, std::span<const Lamp> lamps, const ViewData& view, f32 dt = 1.0F / 60.0F);
    /// Those whose shadows can be seen. The ones of a lamp come one after the other.
    [[nodiscard]] std::span<const Side> sides() const { return sides_; }
    /// Whether the side has to be drawn, now that it has these things in it. After that it counts as drawn.
    [[nodiscard]] bool change(const Side& side, u64 things);

    // For Lights

    /// All sides of all lamps, or nothing without a lamp that has a shadow
    [[nodiscard]] const std::optional<GraphImage>& map() const { return map_; }
    /// One for each lamp of begin()
    [[nodiscard]] std::span<const LampShadow> lamps() const { return lamps_; }

    /// What a lamp sees on one of its sides: +x, -x, +y, -y, +z, -z. All six have everything, and a little more for the filter at the edges.
    [[nodiscard]] static mat4f sideOf(vec3f lamp, u32 side, u32 size);

  private:
    /// A lamp that has its own part of the map
    struct Place {
        vec3f lamp{0.0F};
        std::array<u64, SIDES> things{};  // What is in the map. ALWAYS: nothing useful
        u64 picture = 0;                  // The last one that used it. 0: none
    };
    struct Wish {
        f32 weight = 0.0F;
        u32 lamp = 0;
        u32 place = NO_INDEX;
        bool has_shadow = false;
        f32 strength = 0.0F;
    };
    /// A lamp of the last picture that wants a shadow
    struct Known {
        vec3f lamp{0.0F};
        bool has_shadow = false;
        f32 strength = 0.0F;
        bool is_found = false;
    };

    /// What a lamp was in the last picture, or nothing when it is new
    [[nodiscard]] Known* recall(vec3f lamp);
    /// Fills wishes_ and lamps_.
    void choose(std::span<const Lamp> lamps, const ViewData& view, u32 most, f32 dt);
    /// Gives each of them a place. One that has not moved keeps the one that it had.
    void settle(std::span<const Lamp> lamps);

  private:
    ImageHnd image_{};
    std::vector<Place> places_;
    std::vector<Known> known_;
    u64 picture_ = 0;
    u32 drawn_ = 0;  // So many sides in this picture
    // Of this picture
    std::vector<Wish> wishes_;
    std::vector<LampShadow> lamps_;
    std::vector<Side> sides_;
    std::optional<GraphImage> map_{};
};
}  // namespace mle
