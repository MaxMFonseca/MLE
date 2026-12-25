#include "Pool.h"

#include <algorithm>
#include <utility>

#include "mle/gpu/Gpu.h"

namespace mle::assets {
struct Pool::Block {
    MLE_NO_COPY_MOVE(Block)

    explicit Block(BufferHnd b) :
        buffer(std::move(b)) {
        const VmaVirtualBlockCreateInfo info{.size = buffer->size(), .flags = 0, .pAllocationCallbacks = nullptr};
        check(vk::Result{vmaCreateVirtualBlock(&info, &places)});
    }
    ~Block() { vmaDestroyVirtualBlock(places); }

    BufferHnd buffer;
    std::mutex mutex;  // For the places
    VmaVirtualBlock places = nullptr;
};

Buffer& Pool::Place::buffer() const {
    return *block->buffer;
}

Expected<Pool::Place> Pool::take(u64 size) {
    const VmaVirtualAllocationCreateInfo info{.size = size, .alignment = ADDRESS_ALIGNMENT, .flags = 0, .pUserData = nullptr};
    const auto take_from = [&](const std::shared_ptr<Block>& block) {
        Place ret{.block = block};
        const std::scoped_lock lock{block->mutex};
        const bool ok = vmaVirtualAllocate(block->places, &info, &ret.id, &ret.offset) == VK_SUCCESS;
        return ok ? Expected<Place>{std::move(ret)} : std::unexpected(Result::ALLOCATION_FAILED);
    };

    const std::scoped_lock lock{mutex_};
    for (const auto& block : blocks_) {
        if (auto place_r = take_from(block)) {
            return place_r;
        }
    }
    auto buffer_r = Gpu::i().create(BufferCI{.name = "Models", .size = std::max(size, buffer_size_)});
    if (!buffer_r && buffer_r.error() == Result::ALLOCATION_FAILED && size < buffer_size_) {
        buffer_r = Gpu::i().create(BufferCI{.name = "Models", .size = size});  // Maybe there is still a gap for this one.
    }
    if (!buffer_r) {
        return std::unexpected(buffer_r.error());
    }
    return take_from(blocks_.emplace_back(std::make_shared<Block>(std::move(*buffer_r))));
}

void Pool::giveBack(Place place, UploadId upload) {
    Gpu::i().retire(
        [place = std::move(place)] {
            const std::scoped_lock lock{place.block->mutex};
            vmaVirtualFree(place.block->places, place.id);
        },
        upload);
}

void Pool::trim() {
    const std::unique_lock lock{mutex_, std::try_to_lock};
    if (!lock) {
        return;  // Somebody makes a new buffer. That takes long, and there is always a next time.
    }
    // Whoever has a place, or had one that the card may still use, has the block too.
    for (auto it = blocks_.begin(); blocks_.size() > 1 && it != blocks_.end();) {
        it = it->use_count() == 1 ? blocks_.erase(it) : it + 1;
    }
}
}  // namespace mle::assets
