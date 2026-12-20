#pragma once

#include <span>
#include <string>
#include <vector>

#include "Houses.h"
#include "Land.h"
#include "Params.h"
#include "Place.h"
#include "Woods.h"
#include "mle/game/Paths.h"
#include "mle/utils/RNG.h"

namespace showcase {
/// The people of a village. In the morning they leave their homes, walk from one place to another, stand together, and go home in the evening. When the land
/// changes they look for another way, and when there is none they wait until there is one.
class Villagers final {
  public:
    explicit Villagers(const Place& place);

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// After the steps of the land, the woods and the houses. Nobody goes through the player.
    void step(f32 dt, f32 hour, const Land& land, const Woods& woods, Houses& houses, const CircleBody& player, Params::Village& params);
    void show(SceneView& view) const;

    [[nodiscard]] usize outside() const;
    [[nodiscard]] usize inside() const { return all_.size() - outside(); }

  private:
    enum class Does : u8 { INSIDE, LEAVES, WALKS, STANDS, WAITS, ENTERS };
    struct One {
        usize home = 0;
        ModelHnd model;
        Color color = Color::WHITE;
        f32 pace = 1.0F;
        f32 leaves = 7.0F;  // The hours at which he does that
        f32 returns = 18.5F;
        Does does = Does::INSIDE;
        f32 since = 0.0F;  // Seconds
        f32 until = 0.0F;  // Seconds that he stands somewhere
        bool goes_home = false;
        bool looks = false;  // For a way, as soon as it is his turn
        bool is_out = false;
        bool has_shadow = false;  // His lantern throws some, until he is inside again.
        vec2f pos{};
        vec2f goal{};
        vec2f faces{};  // When he is there
        vec2f move{};
        f32 angle = 0.0F;
        f32 stuck = 0.0F;  // Seconds
        std::vector<vec2f> way{};
        usize corner = 0;  // Of the way, the next one
        Moving<cook::Transform> place{};
        AnimPlayer anim{};
    };

    void resize(usize count, const Houses& houses);
    void begin(One& one, Does does);
    /// He wants to go to one of the places where people meet, or home.
    void chooseGoal(One& one, bool goes_home, const Land& land, const Houses& houses);
    void lookForWay(One& one, const Land& land);
    /// The closest place where somebody can walk
    [[nodiscard]] std::optional<vec2f> shore(vec2f pos) const;
    void stepOne(f32 dt, f32 hour, One& one, const Land& land, const Houses& houses);
    /// True: he is there.
    bool walk(f32 dt, One& one);
    void turnTo(f32 dt, One& one, vec2f way);
    void goOut(One& one, bool is_out);
    [[nodiscard]] usize hasLanterns() const { return lantern_light_ > 0.0F ? 1 : 0; }
    void push(const CircleBody& player, const Woods& woods);
    void blockCells(const Land& land, const Rectf& area);
    void blockCell(vec2i cell, const Land& land);

  private:
    std::vector<vec2f> spots_;
    std::vector<CircleBody> obstacles_;
    std::vector<Wall> walls_;
    PathGrid solid_;   // What never changes
    PathGrid trunks_;  // Only the trees
    PathGrid paths_;   // Everything
    std::vector<ModelHnd> models_;
    ModelHnd lantern_;
    std::array<ClipHnd, 2> stand_;  // Without and with a lantern
    std::array<ClipHnd, 2> walk_;
    std::vector<One> all_;
    std::vector<CircleBody> bodies_;
    usize turn_ = 0;  // Whose turn it is to look for a way
    f32 lantern_light_ = 0.0F;
    bool has_begun_ = false;
    RNG rng_{31};
};
}  // namespace showcase
