#include "Model.h"

#include <algorithm>
#include <atomic>

#include "Assets.h"
#include "mle/core/Logger.h"

namespace mle {
const cook::SkeletonInfo* Model::skeleton() const {
    const auto* const part = alsoNeeds();
    return part != nullptr ? &std::get<cook::SkeletonInfo>(part->info) : nullptr;
}

const cook::MeshInfo::Socket* Model::socket(std::string_view name) const {
    const auto it = std::ranges::find(info().sockets, name, &cook::MeshInfo::Socket::name);
    return it != info().sockets.end() ? &*it : nullptr;
}

u32 Model::joint(std::string_view name) const {
    if (const auto* const bones = skeleton()) {
        const auto it = std::ranges::find(bones->joints, name, &cook::SkeletonInfo::Joint::name);
        if (it != bones->joints.end()) {
            return as<u32>(it - bones->joints.begin());
        }
    }
    if (state() == AssetState::READY) {
        MLE_E_EVERY(10s, "{} has no joint \"{}\"", front_->name, name);
    }
    return cook::NONE;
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

u64 Geometry::nextNumber() {
    static std::atomic<u64> last = 0;
    return ++last;
}

void Model::show() {
    if (on_card_.empty()) {
        geometry_ = Assets::i().box(bounds());
        geometry_.number = Geometry::nextNumber();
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
        .number = Geometry::nextNumber(),
    };
    if (const auto* const joints = skeleton()) {
        bytes_ = on_card_.back()->copy;
        inverse_bind_ = joints->data(*bytes_).inverse_bind;
        geometry_.skin = place.address() + offsets.skin;
    }
}
}  // namespace mle
