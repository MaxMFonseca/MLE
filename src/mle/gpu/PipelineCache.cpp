#include "PipelineCache.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <utility>

#include "Gpu.h"
#include "mle/core/Logger.h"
#include "mle/core/SaveFile.h"

namespace mle {
namespace {
constexpr u32 VERSION = 1;

/// Stands in front of the data. Drivers look at some of it too, but not all of them well enough to survive the data of another one.
struct Key {
    u32 vendor = 0;
    u32 card = 0;
    u32 driver = 0;
    std::array<u8, VK_UUID_SIZE> cache{};

    bool operator==(const Key&) const = default;
};

Key keyOf(const GpuCard& card) {
    return {.vendor = card.props.vendorID, .card = card.props.deviceID, .driver = card.props.driverVersion, .cache = card.props.pipelineCacheUUID};
}
}  // namespace

PipelineCache::PipelineCache(Path file) :
    file_(std::move(file)) {
    const auto& gpu = Gpu::i();
    Bytes data;
    if (const auto save_r = SaveFile::read(file_)) {
        Key key;
        if (save_r->version == VERSION && save_r->bytes.size() >= sizeof(Key)) {
            std::memcpy(&key, save_r->bytes.data(), sizeof(Key));
        }
        if (key == keyOf(gpu.card())) {
            data.assign(save_r->bytes.begin() + sizeof(Key), save_r->bytes.end());
        } else {
            MLE_I("The card or its driver is another one than before, so all pipelines are compiled again");
        }
    } else if (save_r.error() != Result::NOT_FOUND) {
        MLE_W("{} cannot be used ({}), so all pipelines are compiled again", file_, save_r.error());
    }
    saved_bytes_ = data.size();
    auto cache_r = gpu.device().createPipelineCache({.initialDataSize = data.size(), .pInitialData = data.data()});
    if (cache_r.result != vk::Result::eSuccess && !data.empty()) {
        MLE_W("The driver does not take {} ({}), so all pipelines are compiled again", file_, vk::to_string(cache_r.result));
        saved_bytes_ = 0;
        cache_r = gpu.device().createPipelineCache({});
    }
    if (cache_r.result == vk::Result::eSuccess) {
        cache_ = cache_r.value;
    }
}

PipelineCache::~PipelineCache() {
    Gpu::i().device().destroyPipelineCache(cache_);
}

void PipelineCache::save() {
    std::scoped_lock lock(mutex_);
    const auto device = Gpu::i().device();
    usize bytes = 0;
    if (!cache_ || device.getPipelineCacheData(cache_, &bytes, nullptr) != vk::Result::eSuccess || bytes == saved_bytes_) {
        return;
    }
    const auto data_r = device.getPipelineCacheData(cache_);
    if (data_r.result != vk::Result::eSuccess) {
        return;
    }
    auto file = toBytes(std::array{keyOf(Gpu::i().card())});
    std::ranges::copy(data_r.value, std::back_inserter(file));
    if (!isError(SaveFile::write(file_, VERSION, file))) {
        saved_bytes_ = data_r.value.size();
    }
}
}  // namespace mle
