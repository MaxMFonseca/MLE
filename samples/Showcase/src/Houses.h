#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "Land.h"
#include "Params.h"
#include "Place.h"
#include "mle/effects/Effects.h"

namespace showcase {
/// The houses of a village and its windmill. They go up and down with the land, and have light in their windows in the evening, one after another.
class Houses final {
  public:
    static constexpr f32 MOST = 3.0F;  ///< Of the slider for the light. A color has no place for more than 1.

    /// The effects have to stay for as long as this.
    Houses(const Place& place, Effects& effects);

    /// The names of all that has to be there before the first picture
    [[nodiscard]] std::vector<std::string> assets() const;
    /// `hour`: time of the day
    void step(f32 dt, f32 hour, const Land& land, Params::Village& params);
    void show(SceneView& view, Params::Village& params) const;

    /// So many of them are somebody's home.
    [[nodiscard]] usize homes() const { return homes_.size(); }
    /// The place in front of a home, and the one behind its door. After the first step
    [[nodiscard]] vec2f door(usize home) const { return all_[homes_[home]].door; }
    [[nodiscard]] vec2f inside(usize home) const { return vec2f{all_[homes_[home]].inside}; }
    /// How high somebody on the way between them is above the ground. Some homes have stairs.
    [[nodiscard]] f32 stairs(usize home, vec2f pos) const;
    /// So many are at home now. Without anybody it stays dark.
    void setPeople(usize home, usize count) { all_[homes_[home]].people = count; }
    [[nodiscard]] usize litWindows() const;

  private:
    /// Those that go on together. A model has up to four groups, and their materials are window_1 to window_4.
    struct Windows {
        f32 from = 0.0F;  // Hours
        f32 to = 0.0F;
        f32 wait = 0.0F;  // Seconds, when somebody has just come home
        Moving<f32> light{0.0F};
    };
    struct House {
        ModelHnd model;
        Place::Role role = Place::Role::HOUSE;
        cook::Transform base{};
        Moving<f32> lift{};
        vec2f door{};
        vec3f inside{};  // z is that above the ground.
        std::optional<vec3f> chimney{};
        std::optional<vec3f> sails{};
        usize people = 0;
        std::array<Windows, 4> windows{};
        EffectHnd smoke{};
    };

    /// Only when its model is there somebody knows where its sockets are.
    static void findSockets(House& house);
    void stepSmoke(f32 hour, House& house);

  private:
    Effects* effects_;
    ModelHnd sails_;
    std::vector<House> all_;
    std::vector<usize> homes_;
    Moving<f32> turn_{};  // Of the sails, in radians
    bool has_begun_ = false;
};
}  // namespace showcase
