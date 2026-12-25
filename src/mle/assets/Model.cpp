#include "Model.h"

#include <algorithm>
#include <iterator>

#include "Assets.h"
#include "mle/cook/Names.h"

namespace mle {
const cook::SkeletonInfo* Model::skeleton() const {
    const auto* const part = alsoNeeds();
    return part != nullptr ? &std::get<cook::SkeletonInfo>(part->info) : nullptr;
}

const cook::MeshInfo::Socket* Model::socket(std::string_view name) const {
    const auto it = std::ranges::find(info().sockets, name, &cook::MeshInfo::Socket::name);
    return it != info().sockets.end() ? &*it : nullptr;
}

std::expected<u32, std::string> Model::findMaterial(std::string_view name) const {
    for (const u32 number : materialNumbers()) {
        if (front_->file.parts()[number].name == name) {
            return number;
        }
    }
    std::vector<std::string> names;
    std::ranges::transform(materialNumbers(), std::back_inserter(names), [this](u32 number) { return front_->file.parts()[number].name; });
    return std::unexpected(cook::thereIsNo("material", name, names));
}

std::vector<u32> Model::materialNumbers() const {
    std::vector<u32> ret;
    for (const auto& submesh : info().submeshes) {
        if (submesh.material != cook::NONE && !std::ranges::contains(ret, submesh.material)) {
            ret.push_back(submesh.material);
        }
    }
    return ret;
}

const Material& Model::material(u32 number) const {
    const auto& assets = Assets::i();
    const Asset* ret = assets.plain_material_.get();
    if (state() != AssetState::READY) {
        ret = state() == AssetState::FAILED ? assets.failed_material_.get() : assets::standIn(cook::Kind::MATERIAL);
    } else if (const auto it = std::ranges::find(materials_, number); it != materials_.end() && !needs_.empty()) {
        ret = needs_[as<usize>(it - materials_.begin())].get();
    }
    return *as<const Material*>(ret);
}

const cook::Part* Model::alsoNeeds() const {
    return info().skeleton != cook::NONE ? &front_->file.parts()[info().skeleton] : nullptr;
}

void Model::show() {
    if (on_card_.empty()) {
        geometry_ = Assets::i().box(bounds());
        return;
    }
    const auto& place = on_card_.front()->place;
    const auto offsets = info().offsets();
    geometry_ = {
        .indices = place.buffer().vk(),
        .first_index = as<u32>((place.offset + offsets.indices) / sizeof(u16)),
        .positions = place.address(),
        .attributes = place.address() + offsets.attributes,
        .mesh = &info(),
    };
    if (const auto* const joints = skeleton()) {
        bytes_ = on_card_.back()->copy;
        inverse_bind_ = joints->data(*bytes_).inverse_bind;
        geometry_.skin = place.address() + offsets.skin;
        geometry_.joints = on_card_.back()->place.address();
    }
}
}  // namespace mle
