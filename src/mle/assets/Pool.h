#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "mle/gpu/Buffer.h"

namespace mle::assets {
/// Places for many things in a few large buffers. A draw only needs their offsets, and models in the same buffer can be drawn together.
/// Any thread.
class Pool final {
  public:
    MLE_NO_COPY_MOVE(Pool)

    struct Block;
    struct Place {
        std::shared_ptr<Block> block{};
        VmaVirtualAllocation id = nullptr;
        u64 offset = 0;  ///< A multiple of 16

        [[nodiscard]] Buffer& buffer() const;
        [[nodiscard]] u64 address() const { return buffer().address() + offset; }
    };

    /// Something that is larger than a buffer gets one of its own.
    explicit Pool(u64 buffer_size) :
        buffer_size_(buffer_size) {}
    ~Pool() = default;

    /// Fails when the card has no memory left for one more buffer.
    [[nodiscard]] Expected<Place> take(u64 size);
    /// Somebody else can have it as soon as the card has finished this upload and all frames so far.
    static void giveBack(Place place, UploadId upload);
    /// Gives the buffers back in which nothing is left, all but one.
    void trim();

  private:
    u64 buffer_size_;
    std::mutex mutex_;
    std::vector<std::shared_ptr<Block>> blocks_;
};
}  // namespace mle::assets
