#include "AssetGroup.h"

#include <algorithm>

namespace mle {
AssetState AssetGroup::Entry::state() const {
    const auto is = [](AssetState state) { return [state](const AssetHnd<Asset>& asset) { return asset.state() == state; }; };
    if (!is_known || std::ranges::any_of(assets, is(AssetState::LOADING))) {
        return AssetState::LOADING;
    }
    return has_failed || std::ranges::any_of(assets, is(AssetState::FAILED)) ? AssetState::FAILED : AssetState::READY;
}

f32 AssetGroup::progress() const {
    if (!state_ || state_->entries.empty()) {
        return 1.0F;
    }
    const std::scoped_lock lock{state_->mutex};
    const auto done = std::ranges::count_if(state_->entries, [](const Entry& entry) { return entry.state() != AssetState::LOADING; });
    return as<f32>(done) / as<f32>(state_->entries.size());
}

std::vector<std::string> AssetGroup::failed() const {
    std::vector<std::string> ret;
    if (state_) {
        const std::scoped_lock lock{state_->mutex};
        for (const auto& entry : state_->entries) {
            if (entry.state() == AssetState::FAILED) {
                ret.push_back(entry.name);
            }
        }
    }
    return ret;
}
}  // namespace mle
