#pragma once

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Asset.h"
#include "MaterialLook.h"
#include "mle/shaders/material.h"

namespace mle {
/// What a surface looks like. mle/materials/standard.lua has everything that a file with one can say.
class Material final : public Asset {
  public:
    static constexpr auto KIND = cook::Kind::MATERIAL;

    Material(assets::FrontHnd front, const cook::Part& part) :
        Asset(std::move(front), part) {}

    // Facts. While a material is loading, they are those of a white surface.

    /// With the pipeline that it needs: alpha, both_sides and surface.
    [[nodiscard]] const MaterialLook& look() const { return *look_; }

    // For drawing, on the render thread

    /// Its place in Assets::materials(). It stays the same as long as somebody has a handle and the material is ready, also when it is loaded again.
    [[nodiscard]] u32 index() const {
        markDrawn();
        return index_;
    }
    /// What shaders find at that place
    [[nodiscard]] MaterialData data() const;

  private:
    friend class Assets;

    /// These places are always taken.
    enum Index : u8 { LOADING, FAILED, PLAIN, FIRST_FREE };

    void show() override { index_ = state() == AssetState::FAILED ? FAILED : LOADING; }
    /// Pictures that have been cooked for something else, like colors instead of normals. One line for each, once all of them are there.
    [[nodiscard]] std::vector<std::string> mistakesInPictures() const;
    /// Calls f(name, number) for the name of each picture and the place where its number belongs. needs_ has them in this order.
    template <typename F>
    static void forEachPicture(const MaterialLook& look, MaterialData& data, const F& f) {
        const std::array numbers{&data.base_color_tex, &data.emission_tex, &data.normal_tex, &data.orm_tex};
        for (usize i = 0; i < numbers.size(); ++i) {
            if (!look.pictures.at(i).empty()) {
                f(look.pictures.at(i), *numbers.at(i));
            }
        }
        for (usize i = 0; i < Surface::MAX_VALUES; ++i) {
            if (!look.surface_pictures.at(i).empty()) {
                f(look.surface_pictures.at(i), data.surface[i]);
            }
        }
    }

    static inline const auto WHITE = std::make_shared<const MaterialLook>();
    std::shared_ptr<const MaterialLook> look_ = WHITE;
    u32 index_ = LOADING;
};
}  // namespace mle
