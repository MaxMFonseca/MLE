#pragma once

#include <span>
#include <string>
#include <vector>

#include "Land.h"
#include "Params.h"
#include "Place.h"
#include "mle/assets/AssetHnd.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// Trees, bushes, grass and flowers. All of them only are where the land is good for them, so they grow on land that somebody has just made, and are gone when
/// the sea comes.
class Woods final {
  public:
    explicit Woods(const Place& place);

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// After the one of the land
    void step(f32 dt, const Land& land, Params::Land& params);
    void show(SceneView& view) const;

    /// A trunk that stands somewhere since the last step, or does not any more
    struct Turn {
        vec2f pos{};
        bool stands = false;
    };
    [[nodiscard]] std::span<const Turn> turns() const { return turns_; }
    [[nodiscard]] usize trees() const { return trees_; }
    void addTrunks(std::vector<CircleBody>& bodies) const;

  private:
    enum class Kind : u8 { TREE, BUSH, GRASS, FLOWER };
    /// Where something can grow
    struct Site {
        Kind kind = Kind::TREE;
        ModelHnd model;
        vec2f pos{};
        f32 angle = 0.0F;
        f32 size = 1.0F;
        f32 patience = 0.0F;   // Seconds until it begins to grow
        bool is_good = false;  // The land there
        bool grows = false;
        f32 until = 0.0F;  // It does.
        f32 part = 0.0F;   // Of its size
        f32 speed = 0.0F;  // Of the part
        Moving<cook::Transform> place{};
    };

    void sow(const Place& place, Kind kind, std::span<const ModelHnd> models, f32 distance);
    [[nodiscard]] static bool isGood(const Site& site, const Heightfield& field);
    /// How much of it is there. It swings a bit, so new trees jump out of the ground. False: it is as it should be already.
    static bool spring(f32 dt, Site& site);

  private:
    std::vector<Site> sites_;  // Trees first. Each kind in an order that has nothing to do with where they are.
    std::vector<Turn> turns_;
    usize trees_ = 0;
    bool has_begun_ = false;
    RNG rng_{23};
};
}  // namespace showcase
