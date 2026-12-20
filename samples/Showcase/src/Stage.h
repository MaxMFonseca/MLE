#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Params.h"
#include "Place.h"
#include "mle/effects/Effects.h"
#include "mle/game/Crowd.h"
#include "mle/lua/TableWriter.h"
#include "mle/math/Heightfield.h"
#include "mle/math/Types3D.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// Buttons of the panel, G.act("bell")
enum class Act : u8 { SHAKE, PUSH, LIGHT, DARK, TOAST, BELL, FLASH, RESTORE, DUSK, DAWN, HEART, AGAIN };

/// What the mouse of the player does to a scene
struct Hand {
    bool plays = false;          ///< Somebody walks around in it. If not, it is behind a menu, on a tour or in photo mode.
    std::optional<Ray3f> ray{};  ///< From the camera through the cursor. None: it is over the panel, or nobody plays.
    bool pulls = false;
    bool digs = false;
    bool flattens = false;
};

/// What only one scene does. All else, like the place, its fires, the player and the camera, is the same code for each of them.
class Stage {
  public:
    MLE_NO_COPY_MOVE(Stage)

    Stage() = default;
    virtual ~Stage() = default;

    /// The names of all that has to be there before the first picture
    [[nodiscard]] virtual std::vector<std::string> assets() const { return {}; }
    virtual void step([[maybe_unused]] f32 dt, [[maybe_unused]] vec2f player, [[maybe_unused]] f32 radius, [[maybe_unused]] Params& params) {}
    /// Before each step
    virtual void touch([[maybe_unused]] const Hand& hand) {}
    /// What everybody stands on, or nothing where the ground is flat
    [[nodiscard]] virtual const Heightfield* ground() const { return nullptr; }
    /// Adds what stands in the way of the player, besides the things of the place.
    virtual void addObstacles([[maybe_unused]] std::vector<CircleBody>& bodies) const {}
    /// After a step: all fires of the place begin to burn now, or go out.
    [[nodiscard]] virtual std::optional<bool> firesTurn() { return std::nullopt; }
    virtual void show([[maybe_unused]] SceneView& view, [[maybe_unused]] vec2f player, [[maybe_unused]] Params& params) const {}
    virtual void act([[maybe_unused]] Act what, [[maybe_unused]] Params& params) {}
    /// A tour begins, and nobody is there to touch something.
    virtual void perform([[maybe_unused]] Params& params) {}
    /// What its pages of the panel want to know, as live.stage
    virtual void tell([[maybe_unused]] lua::TableWriter& w) const {}
};

/// The place and the effects have to stay for as long as the stage.
[[nodiscard]] std::unique_ptr<Stage> makeStage(SceneId id, const Place& place, Effects& effects);
}  // namespace showcase
