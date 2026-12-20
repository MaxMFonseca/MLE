#pragma once

#include <map>
#include <span>
#include <string>
#include <vector>

#include "Messages.h"
#include "Room.h"
#include "Rules.h"
#include "mle/assets/Assets.h"
#include "mle/effects/Effects.h"
#include "mle/scene/Anim.h"
#include "mle/scene/Moving.h"
#include "mle/scene/Scene.h"
#include "mle/ui/Painter.h"

namespace arena {
/// What the rules and the room look like: models, clips and effects. The fight itself knows only their names.
class Look final {
  public:
    Look() = default;
    /// The effects have to stay for as long as this.
    Look(const Rules& rules, const Room& room, Effects& effects);

    /// All that has to be there before the first picture
    [[nodiscard]] AssetGroup assets() const;
    /// Everybody who is there in this step. Who is not in the list any more is gone.
    void step(std::span<const Seen> all);
    void show(SceneView& view, f64 seconds) const;
    /// Health, names and what the blows have done. `own` is the player who sees it: the HUD has all that about them.
    void paint(ui::Painter& painter, u64 own) const;

  private:
    struct KindLook {
        ModelHnd model;
        ModelHnd weapon;
        std::map<Act, ClipHnd> clips;
        f32 reach = 0.0F;
        f32 health = 1.0F;
        f32 width = 40.0F;        // Of the bar with its health
        std::map<Act, f32> hits;  // The seconds until a blow of this kind hits
    };
    struct Thing {
        ModelHnd model;
        Room::Thing at;
        EffectHnd embers{};
    };
    struct Body {
        u8 kind = 0;
        Color color{1.0F, 1.0F, 1.0F};
        f32 opacity = 1.0F;  // The dead fade away.
        Moving<cook::Transform> place{};
        AnimPlayer anim{};
        AnimPlayer arms = AnimPlayer::over();  // The blows of somebody who runs
        u32 acts = 0;
        Moving<f32> blow{};  // 0 to 1: how far it is on the way to where it hits. 0 is none.
        u8 hurts = 0;
        f32 health = 0.0F;
        std::string name{};  // Of a player
        EffectHnd dust{};    // As long as it dashes
        bool is_there = false;
    };

    /// What a blow has done. It flies up.
    struct Number {
        u64 of = 0;  // Who has got it
        Moving<vec3f> pos{};
        std::string text{};
        Color color{};
        f32 age = 0.0F;
    };

    [[nodiscard]] vec3f headOf(const Body& body, const cook::Transform& place) const;
    void show(const Body& body, SceneView& view) const;
    void playClips(Body& body, const Seen& who, bool is_new) const;
    void playEffects(Body& body, const Seen& who, bool is_new);

  private:
    std::vector<KindLook> kinds_;  // The player comes first.
    std::vector<Thing> things_;
    ModelHnd flame_;
    Effects* effects_ = nullptr;
    std::map<u64, Body> bodies_;
    std::vector<Number> numbers_;
};
}  // namespace arena
