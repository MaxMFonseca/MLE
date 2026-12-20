#pragma once

#include <array>
#include <string>
#include <vector>

#include "Fight.h"
#include "Stage.h"
#include "mle/scene/Anim.h"

namespace showcase {
/// They come from all sides, and the weapons fire on their own. Fight has the rules, and this shows them: it adds parts of its own to the same entities, like
/// the clip that a foe plays or the trail of a fireball, so they go when the entity goes. Whatever has a Glow is a lamp.
class Swarm final : public Stage {
  public:
    Swarm(const Place& place, Effects& effects);

    [[nodiscard]] std::vector<std::string> assets() const override;
    void touch(const Hand& hand) override;
    void step(f32 dt, vec2f player, f32 radius, Params& params) override;
    void show(SceneView& view, vec2f player, Params& params) const override;
    void act(Act what, Params& params) override;
    void perform(Params& params) override;
    void tell(lua::TableWriter& w) const override;

  private:
    struct Look {
        ModelHnd model;
        ClipHnd rises;
        ClipHnd runs;
        ClipHnd bites;
        ClipHnd falls;
        f32 size = 1.0F;
        f32 feet = 1.0F;  // Meters per second in the clip `runs`, when its size is 1
    };

    void begin(bool is_to_look_at);
    void animate(f32 dt);
    void trail();
    void playEvents(vec2f player);
    void stepMusic(f32 dt, Params::Sound& params) const;
    void showFoes(SceneView& view) const;
    void showLamps(SceneView& view, Params::Swarm& params) const;

  private:
    Effects* effects_;
    Fight fight_;
    std::array<Look, 3> looks_;  // In the order of FoeKind
    ModelHnd ball_;
    bool plays_ = false;
    bool has_played_ = false;
    vec2f wave_at_{0.0F};     // The ring of a new level, on the ground
    Moving<f32> wave_{1.0F};  // 0 to 1, how far it has come
    f32 ms_ = 0.0F;           // For one step of the fight, smooth enough to be read
};
}  // namespace showcase
