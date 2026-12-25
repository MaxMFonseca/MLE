#include "Cache.h"

#include <algorithm>
#include <string_view>

#include "mle/gpu/Gpu.h"

namespace mle {
namespace {
ImageHnd makeImage(const char* name, const GraphImageCI& ci, ImageUseFlags use) {
    return unwrap(Gpu::i().create(ImageCI{.name = name, .format = ci.format, .extent = ci.extent, .mips = ci.mips, .layers = ci.layers, .use = use}));
}
}  // namespace

void* Arena::alloc(usize size, usize alignment) {
    constexpr usize FIRST_SIZE = 16'384;
    usize place = alignUp(used_, alignment);
    if (place + size > size_) {
        size_ = std::max({FIRST_SIZE, 2 * size_, size});
        blocks_.push_back(std::make_unique_for_overwrite<std::byte[]>(size_));
        place = 0;
    }
    used_ = place + size;
    return blocks_.back().get() + place;
}

void Arena::clear() {
    if (blocks_.size() > 1) {
        blocks_.erase(blocks_.begin(), blocks_.end() - 1);
    }
    used_ = 0;
}

u64 GraphCache::memory() const {
    const auto size_of = [](const GraphImageCI& ci) { return imageBytes(ci.format, ci.extent, ci.mips, ci.layers); };
    u64 ret = 0;
    for (const auto& kept : kept_) {
        ret += kept.image ? size_of(kept.like.image) : kept.like.bytes;
    }
    for (const auto& history : histories_) {
        ret += size_of(history.like) * as<u64>(std::ranges::count_if(history.images, [](const auto& image) { return image != nullptr; }));
    }
    return ret;
}

void GraphCache::findReal() {
    real_.clear();
    for (const auto& slot : plan_.slots) {
        const auto& resource = desc_.resources[slot.resource];
        auto real = behind_[slot.resource];
        if (real.history != NO_INDEX) {
            auto& history = histories_[real.history];
            auto& image = history.images.at(1 - history.newest);
            // The next frame may want to test against the depth, and passes may come back that need something else.
            const bool is_depth = fmtInfo(history.like.format).aspect == vk::ImageAspectFlagBits::eDepth;
            const auto use = slot.use | (is_depth ? ImageUseFlagBits::TARGET : ImageUseFlags{}) | (image ? image->use() : ImageUseFlags{});
            if (!image || image->use() != use) {
                image = makeImage(resource.name, resource.image, use);
            }
            real.image = image.get();
        } else if (!resource.external) {
            real = keep(slot);
        }
        MLE_CHECK(resource.isImage() ? real.image->ready() : real.buffer->ready(), "'{}' is still on its way to the card", resource.name);
        MLE_CHECK(!resource.isImage() || real.image->use().all(slot.use), "the image '{}' was not made with .use = {}, which its passes need", resource.name,
                  slot.use);
        real_.push_back(real);
    }
}

GraphCache::Real GraphCache::keep(const GraphPlan::Slot& slot) {
    const auto& like = desc_.resources[slot.resource];
    auto kept = std::ranges::find_if(kept_, [&](const Kept& k) {
        const bool same = k.like.image == like.image && k.like.bytes == like.bytes && k.use == slot.use;
        return same && k.graph != graph_ && std::string_view{k.like.name} == std::string_view{like.name};
    });
    if (kept == kept_.end()) {
        kept = kept_.insert(kept, {.like = like, .use = slot.use});
        if (like.isImage()) {
            kept->image = makeImage(like.name, like.image, slot.use);
        } else {
            kept->buffer = unwrap(Gpu::i().create(BufferCI{.name = like.name, .size = like.bytes}));
        }
    }
    kept->graph = graph_;
    kept->frame = frame_;
    return {.image = kept->image.get(), .buffer = kept->buffer.get()};
}

void GraphCache::dropOld() {
    constexpr u64 KEEP_FOR = 3;  // Frames
    const auto is_old = [this](const auto& it) { return it.frame + KEEP_FOR < frame_; };
    std::erase_if(kept_, is_old);
    std::erase_if(histories_, is_old);
}
}  // namespace mle
