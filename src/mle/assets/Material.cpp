#include "Material.h"

#include <algorithm>
#include <iterator>

#include "AssetHnd.h"
#include "Texture.h"

namespace mle {
MaterialData Material::data() const {
    MaterialData ret{
        .base_color = look_->base_color,
        .emission = look_->emission,
        .metallic = look_->metallic,
        .roughness = look_->roughness,
        .normal_strength = look_->normal_strength,
        .occlusion_strength = look_->occlusion_strength,
        .cutoff = look_->alpha == MaterialLook::Alpha::MASK ? look_->cutoff : 0.0F,
        .base_color_tex = NO_PICTURE,
        .emission_tex = NO_PICTURE,
        .normal_tex = NO_PICTURE,
        .orm_tex = NO_PICTURE,
        .flags = 0,
        .thing_color = look_->thing_color,
        .pad = {},
        .surface = {},
    };
    if (look_->surface) {
        std::ranges::copy(look_->values, std::begin(ret.surface));
        for (const auto& parameter : look_->surface->parameters) {
            ret.surface[parameter.first] = parameter.type == Surface::Type::PICTURE ? NO_PICTURE : ret.surface[parameter.first];
        }
    }
    usize next = 0;
    forEachPicture(*look_, ret, [&](const std::string& /*name*/, u32& number) {
        const auto& texture = *as<const Texture*>(needs_[next++].get());
        number = texture.image_->tex();
        if (&number == &ret.base_color_tex && texture.state() == AssetState::READY && texture.info().premultiplied) {
            ret.flags |= MATERIAL_PREMULTIPLIED;
        }
    });
    return ret;
}

std::vector<std::string> Material::mistakesInPictures() const {
    std::vector<std::string> ret;
    MaterialData data{};
    usize next = 0;
    forEachPicture(*look_, data, [&](const std::string& name, const u32& number) {
        const auto& texture = *as<const Texture*>(needs_[next++].get());
        const bool has_colors = texture.info().format == cook::TextureFormat::RGBA8_SRGB || texture.info().format == cook::TextureFormat::BC7_SRGB;
        const bool is_normal = &number == &data.normal_tex;
        if (texture.state() == AssetState::READY && has_colors && (is_normal || &number == &data.orm_tex)) {
            ret.push_back(fmt::format("{} was cooked as a picture with colors, but this one has numbers in it. Write use = \"{}\" for it into cook.lua", name,
                                      is_normal ? "normal" : "data"));
        }
    });
    return ret;
}
}  // namespace mle
