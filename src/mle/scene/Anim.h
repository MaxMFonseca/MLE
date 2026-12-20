#pragma once

#include <array>
#include <functional>
#include <span>

#include "mle/assets/AssetHnd.h"
#include "mle/assets/Clip.h"

namespace mle {
/// How a clip begins
struct AnimPlay {
    f32 fade = 0.15F;  ///< Seconds until nothing is left of what was there before
    f32 speed = 1.0F;
    bool restart = false;  ///< Also when it plays already
};

/// What a character does: the clip that it plays, and for a moment those that it comes from.
///
/// anim_.play(is_running ? run_ : idle_);  // In every step. The same one again changes nothing but its speed.
/// anim_.advance(GameClock::STEP_SECONDS, [&](const auto& event) { if (event.name == "hit") hit(); });
/// model.anim = anim_;                     // See SceneModel.
///
/// Times and events are facts of a clip, so they do not wait until it has loaded.
class AnimPlayer final {
  public:
    using OnEvent = std::function<void(const cook::ClipInfo::Event&)>;

    /// For SceneModel::over: it begins with nothing, so its first clip has a fade like all others.
    [[nodiscard]] static AnimPlayer over();

    void play(const ClipHnd& clip, const AnimPlay& how = {});
    void setSpeed(f32 speed);

    /// Once in every step of the game, also with 0 seconds when it stands still, or the pictures show its last movement again and again. The events
    /// are those of the newest clip that are in this step, each time that it gets there. They may call play(), but must not destroy the player.
    void advance(f32 seconds, const OnEvent& on_event = {});

    [[nodiscard]] bool playing(const ClipHnd& clip) const { return count_ > 0 && newest().clip == clip; }
    /// It has come to its end and stays there. Clips that loop never do.
    [[nodiscard]] bool done() const;
    /// Of the clip that it plays, from 0 to its duration
    [[nodiscard]] f32 time() const { return count_ > 0 ? newest().time : 0.0F; }

    /// Each joint relative to its parent, `alpha` of the way from the step before the last one to the last one. An empty handle, and a clip for
    /// other joints, are the pose of rest. A clip that still loads shows nothing yet, and what was there before stays. `out` has a place for each
    /// joint. Render thread.
    void sample(f32 alpha, const cook::SkeletonInfo& skeleton, std::span<cook::Transform> out) const;
    /// Changes the joint `from` in the pose of a whole skeleton, and all that hang on it. An empty handle, and a clip for other joints, show what is in
    /// the pose already. In the space of the model, `from` turns as its clip says, whatever the joints above it do. So a chest does not sway with the
    /// hips of somebody who runs.
    void sampleOver(f32 alpha, const cook::SkeletonInfo& skeleton, u32 from, std::span<cook::Transform> pose) const;

  private:
    struct Layer {
        ClipHnd clip;
        f32 time = 0.0F;
        f32 moved = 0.0F;  // In the last step
        f32 speed = 1.0F;
        f32 fade = 0.0F;
        f32 weight = 1.0F;  // Of this one over all below it
        f32 weight_before = 1.0F;
        bool ended = false;  // It was there in the step before, too.
    };
    static f32 weightAt(const Layer& layer, f32 alpha);
    /// The pose of this one alone, for all joints. False: it has none for them.
    static bool pose(const Layer& layer, f32 alpha, const cook::SkeletonInfo& skeleton, std::span<cook::Transform> out);
    [[nodiscard]] const Layer& newest() const { return layers_.at(count_ - 1); }
    void removeOldest(usize count);

    /// The oldest one comes first. One more fade in the same moment, and it is gone at once.
    std::array<Layer, 4> layers_;
    u32 count_ = 0;
    u32 plays_ = 0;  // How often something has begun
};
}  // namespace mle
