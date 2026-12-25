#include "Asset.h"

#include "AssetHnd.h"
#include "Assets.h"

namespace mle {
Asset::Asset(assets::FrontHnd front, const cook::Part& part) :
    front_(std::move(front)),
    part_(&part) {
}

Asset::~Asset() = default;

void Asset::markDrawn() const {
    const u64 now = Assets::i().frame_.load(std::memory_order_relaxed);
    if (last_drawn_.load(std::memory_order_relaxed) != now) {  // Many threads may read this, so it is not written each time.
        last_drawn_.store(now, std::memory_order_relaxed);
    }
}
}  // namespace mle
