#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "EffectHnd.h"
#include "EffectLook.h"
#include "Particles.h"
#include "mle/assets/AssetGroup.h"
#include "mle/lighting/RadianceCascades.h"
#include "mle/scene/Moving.h"
#include "mle/utils/RNG.h"

namespace mle {
class Lua;
struct SceneView;

struct EffectCI {
    vec3f pos{0.0F};
    vec3f dir{0.0F, 0.0F, 1.0F};
    Color color = Color::WHITE;  ///< Times the colors of its file, also that of its light
    f32 size = 1.0F;             ///< Of everything: particles, their ways and the light
    u64 seed = 0;                ///< The same one gives the same particles. 0: each time others
};

/// Fire, sparks and smoke. A layer has it as a member, for what it shows of its world. Nothing in the rules of a game may depend on it.
///
/// effects_.play("hit", {.pos = place, .dir = back});  // effects/hit.lua
/// trail_ = effects_.start("trail", {.pos = pos});     // Until the handle is gone
/// trail_.setPos(pos);                                 // In every step
/// effects_.step(step.dt);                             // After that
/// effects_.draw(view);                                // In draw(), with every SceneView
///
/// When there are many particles, fewer new ones come, first those of effects that matter least. The light of an effect stays the same.
/// Setting: gfx.particles. Game thread.
class Effects final {
  public:
    MLE_NO_COPY_MOVE(Effects)

    /// Client::i().lua() for a layer
    explicit Effects(Lua& lua);
    ~Effects() = default;

    void play(std::string_view name, const EffectCI& ci);
    [[nodiscard]] EffectHnd start(std::string_view name, const EffectCI& ci);
    void step(f32 dt);
    void draw(SceneView& view) const;
    /// Everything is gone at once, for another world.
    void clear();  // Handles do nothing any more.

    /// Reads these files now, for example in the constructor of a layer. Otherwise that happens when somebody plays one for the first time.
    void load(const std::vector<std::string>& names);
    /// Their pictures. Any thread may call it while nobody loads, so Layer::load() can wait for them.
    [[nodiscard]] AssetGroup assets() const;
    /// For Layer::reload(). A file that cannot be used changes nothing. What is there already keeps its old look.
    void reload(const std::vector<std::string>& files);

    [[nodiscard]] usize count() const { return alive_.size(); }

  private:
    using Look = std::shared_ptr<const EffectLook>;
    /// An effect that is not over
    struct Running {
        std::string name;
        Look look;
        std::shared_ptr<EffectHnd::Wish> wish;
        vec3f pos{0.0F};
        vec3f color{1.0F};  // Linear
        f32 size = 1.0F;
        bool is_once = false;
        f32 seconds = 0.0F;
        Moving<GlowingLight> light{};
        f32 since_end = 0.0F;  // For its light
        RNG rng{0};
        std::vector<f32> rests;  // Three for each part: particles that are not whole yet, of per_second, of per_meter, and after there are fewer
    };

    [[nodiscard]] Look find(std::string_view name);
    [[nodiscard]] Look read(const std::string& name);
    std::shared_ptr<EffectHnd::Wish> begin(std::string_view name, const EffectCI& ci, bool is_once);
    void emit(Running& one, f32 dt);
    /// `ago`: seconds before the end of this step. False: there is no place, also not for the next one.
    bool bear(Running& one, const EffectPart& part, vec3f pos, f32 ago);
    [[nodiscard]] GlowingLight lightOf(const Running& one) const;
    /// How many of the new particles of this effect there is place for, 0 to 1. What matters less does not count, because it can go.
    [[nodiscard]] f32 share(const Running& one) const;

  private:
    Lua* lua_;
    std::map<std::string, Look, std::less<>> looks_;  // Null for those that cannot be read
    std::vector<Look> all_looks_;                     // Old ones too, as long as particles have them
    std::vector<Running> running_;
    std::vector<Particle> alive_;
    std::vector<std::pair<f32, u32>> counts_;  // How many of them are so important
    std::vector<Moving<GlowingLight>> lights_;
    RNG seeds_;
    u32 most_ = 0;
    f32 dt_ = 0.0F;
};
}  // namespace mle
