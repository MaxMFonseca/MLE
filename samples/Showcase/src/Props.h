#pragma once

#include <map>
#include <string>
#include <vector>

#include "Params.h"
#include "Place.h"
#include "ShowPass.h"
#include "mle/effects/Effects.h"
#include "mle/math/Heightfield.h"
#include "mle/scene/Anim.h"
#include "mle/scene/Scene.h"

namespace showcase {
/// All that a place is full of: things that stand there, their fires, and people who always do the same.
class Props final {
  public:
    Props() = default;
    /// The effects have to stay for as long as this.
    Props(const Place& place, Effects& effects);

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// All of them stand on the land, if there is any.
    void step(f32 dt, f64 seconds, const Heightfield* land = nullptr);
    void show(SceneView& view, Extras& extras, Params& params) const;

    enum class Touched : u8 { NOTHING, FIRE, HOST, BELL, HEART };
    /// What is next to this place: a fire burns or goes out, and the host gives a toast. The bell is something for the stage.
    Touched touch(vec2f pos);
    /// All of them, one after the other, beginning here
    void lightAll(bool on, vec2f pos);
    /// The host gives one, and all others who have such a clip drink with him, those first who are close to him.
    void toast();
    /// The place of what touch() would take
    [[nodiscard]] std::optional<vec3f> inReach(vec2f pos) const;

  private:
    struct Fire {
        // On flat ground:
        std::vector<vec3f> flames;  // Where each one begins
        vec3f lamp{0.0F};           // Where its light comes from
        vec3f middle{};
        EffectHnd embers{};
        bool on = true;
        f32 wait = 0.0F;             // Seconds until `on` is true for it too
        Moving<f32> strength{1.0F};  // 0: it is out
    };
    struct Thing {
        ModelHnd model;
        Place::Thing at;
        Moving<f32> lift{};  // Height of the land under it
        Fire fire{};
        ClipHnd clip{};
        ClipHnd toast{};
        f32 until_toast = 0.0F;  // Seconds
        f32 toast_left = 0.0F;
        AnimPlayer anim{};
        std::map<std::string, ModelHnd> holds{};
    };

    /// Only when its model is there somebody knows where its sockets are.
    static void findFlames(Thing& thing);
    void stepFire(f32 dt, Thing& thing);
    static void animate(f32 dt, usize number, Thing& thing);
    [[nodiscard]] const Thing* nearest(vec2f pos) const;
    void showThing(const Thing& thing, SceneView& view, Extras& extras, Params& params) const;
    void showFire(const Thing& thing, SceneView& view, Params::Fires& params) const;

  private:
    Effects* effects_ = nullptr;
    std::vector<Thing> things_;
    ModelHnd flame_;
    f64 seconds_ = 0.0;
    bool stands_ = false;  // Not before the first step
};
}  // namespace showcase
