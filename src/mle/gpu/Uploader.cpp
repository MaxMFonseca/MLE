#include "Uploader.h"

#include <algorithm>
#include <cstring>

#include "Gpu.h"
#include "mle/core/Profiler.h"
#include "mle/core/Threads.h"

namespace mle {
namespace {
using Stage = vk::PipelineStageFlagBits2;
using Access = vk::AccessFlagBits2;
constexpr auto ANY_ACCESS = Access::eMemoryRead | Access::eMemoryWrite;

// Enough for a pixel or block of every format, and for queues that only copy.
constexpr u64 ALIGNMENT = 16;
}  // namespace

Uploader::Uploader(BufferHnd ring) :
    ring_(std::move(ring)),
    thread_([this] {
        threads::setCurrent(ThreadRole::OTHER, "Upload");
        run();
        {
            std::scoped_lock lock(mutex_);
            ended_ = true;
        }
        submitted_cv_.notify_all();
    }) {
}

Uploader::~Uploader() {
    {
        std::scoped_lock lock(mutex_);
        stop_ = true;
    }
    work_cv_.notify_all();
    thread_.join();
}

QueueId Uploader::queueForNew(const Image& image) {
    return image.shared() ? Gpu::i().uploadQueue() : QueueId::GRAPHICS;
}

void Uploader::addNew(Buffer& to, Bytes data) {
    to.first_upload_ = addUnused(to, 0, std::move(data));
}

void Uploader::addNew(Image& to, Bytes data) {
    std::vector<Region> regions;
    for (u32 mip = 0; mip < to.mips(); ++mip) {
        const vec2u extent = to.extent(mip);
        regions.push_back({.bytes = imageBytes(to.format(), extent, 1, to.layers()), .mip = mip, .layers = to.layers(), .extent = extent});
    }
    Request request{
        .data = std::move(data),
        .regions = std::move(regions),
        .image = to.vk(),
        .aspect = fmtInfo(to.format()).aspect,
        .queue = queueForNew(to),
        .is_new = true,
    };
    to.filled_ = true;
    to.first_upload_ = push(std::move(request), to.last_upload_);
}

UploadId Uploader::addUnused(Buffer& to, u64 offset, Bytes data) {
    const Region region{.bytes = data.size()};
    return push({.data = std::move(data), .regions = {region}, .buffer = to.vk(), .offset = offset, .queue = Gpu::i().uploadQueue(), .is_new = true},
                to.last_upload_);
}

UploadId Uploader::add(Buffer& to, u64 offset, Bytes data) {
    const Region region{.bytes = data.size()};
    const u64 after = Gpu::i().uploadQueue() == QueueId::GRAPHICS ? 0 : to.first_upload_.value;
    return push({.data = std::move(data), .regions = {region}, .buffer = to.vk(), .offset = offset, .after = after}, to.last_upload_);
}

UploadId Uploader::add(Image& to, const ImagePart& part, Bytes data) {
    const Region region{.bytes = data.size(), .mip = part.mip, .layer = part.layer, .offset = part.offset, .extent = part.extent};
    const u64 after = queueForNew(to) == QueueId::GRAPHICS ? 0 : to.first_upload_.value;
    return push({.data = std::move(data), .regions = {region}, .image = to.vk(), .aspect = fmtInfo(to.format()).aspect, .after = after}, to.last_upload_);
}

UploadId Uploader::push(Request request, std::atomic<u64>& last_upload) {
    UploadId ret;
    {
        std::scoped_lock lock(mutex_);
        ret.value = request.id = ++added_;
        last_upload.store(ret.value, std::memory_order_release);
        requests_.push_back(std::move(request));
    }
    work_cv_.notify_one();
    return ret;
}

Expected<GpuPoint> Uploader::wait(std::chrono::nanoseconds timeout) {
    const auto end = std::chrono::steady_clock::now() + std::min<std::chrono::nanoseconds>(timeout, 24h);
    std::unique_lock lock(mutex_);
    if (!submitted_cv_.wait_until(lock, end, [this, id = added_] { return submitted_ >= id || ended_; })) {
        return std::unexpected(Result::TIMEOUT);
    }
    if (ended_) {
        return std::unexpected(Result::DEVICE_LOST);
    }
    const auto points = submitted_points_;
    lock.unlock();
    for (const auto& point : points) {
        if (const auto res = Gpu::i().wait(point, end - std::chrono::steady_clock::now()); isError(res)) {
            return std::unexpected(res);
        }
    }
    lock.lock();
    collect();
    return arrived_transfer_;
}

GpuPoint Uploader::makeReady() {
    std::scoped_lock lock(mutex_);
    collect();
    ready_.store(arrived_, std::memory_order_release);
    return arrived_transfer_;
}

void Uploader::collect() {
    const auto done = [](const GpuPoint& point) { return Gpu::i().done(point); };
    while (!batches_.empty() && std::ranges::all_of(batches_.front().points, done)) {
        const auto& batch = batches_.front();
        arrived_ = batch.last_id;
        if (const auto& point = batch.points.back(); point.value > 0) {
            arrived_transfer_ = point;
        }
        ring_begin_ = std::max(ring_begin_, batch.ring_end);
        batches_.pop_front();
    }
}

void Uploader::run() {
    std::vector<Request> todo;
    while (true) {
        {
            std::unique_lock lock(mutex_);
            work_cv_.wait(lock, [this] { return stop_ || !requests_.empty(); });
            if (stop_) {
                return;
            }
            todo.swap(requests_);
        }
        MLE_PERF_SCOPE("Upload");
        if (!std::ranges::all_of(todo, [this](Request& request) { return copy(request); }) || !submit()) {
            return;
        }
        todo.clear();
    }
}

bool Uploader::copy(Request& request) {
    if (!waitFor(request.after)) {
        return false;
    }
    u64 size = 0;
    for (const auto& region : request.regions) {
        size += alignUp(region.bytes, ALIGNMENT);
    }
    const auto space = reserve(size);
    if (!space) {
        return false;
    }

    u64 from = 0;
    u64 to = 0;
    for (const auto& region : request.regions) {
        std::memcpy(space->cpu + to, request.data.data() + from, region.bytes);
        from += region.bytes;
        to += alignUp(region.bytes, ALIGNMENT);
    }
    record(request, *space);
    request.data = Bytes{};

    batch_.last_id = request.id;
    batch_.bytes += size;
    if (big_) {
        // Its memory goes at once, because several of them could need more than there is. That takes milliseconds, so no frame may do it.
        if (!waitFor(request.id)) {
            return false;
        }
        Buffer::destroyNow(std::move(big_));
        return true;
    }
    // The card can begin while the next ones are copied.
    return batch_.bytes < ring_->size() / 4 || submit();
}

std::optional<Uploader::Space> Uploader::reserve(u64 size) {
    const u64 ring = ring_->size();
    if (size > ring) {
        big_ = unwrap(Buffer::create({.name = "Big upload", .size = size}, Buffer::Kind::STAGING));
        return Space{.buffer = big_->vk(), .cpu = big_->mapped_};
    }

    while (true) {
        u64 oldest = 0;
        {
            std::scoped_lock lock(mutex_);
            collect();
            if (ring_begin_ == ring_end_) {
                ring_begin_ = ring_end_ = alignUp(ring_end_, ring);  // It is empty, so even the largest upload fits.
            }
            // It has to be in one piece.
            const u64 at = ring_end_ % ring + size <= ring ? ring_end_ : alignUp(ring_end_, ring);
            if (at + size - ring_begin_ <= ring) {
                ring_end_ = at + size;
                return Space{.buffer = ring_->vk(), .offset = at % ring, .cpu = ring_->mapped_ + at % ring};
            }
            oldest = batches_.empty() ? batch_.last_id : batches_.front().last_id;
        }
        if (!waitFor(oldest)) {
            return {};
        }
    }
}

void Uploader::record(const Request& request, const Space& space) {
    auto& recording = recordings_.at(std::to_underlying(request.queue));
    auto& cmd = recording.cmd;
    if (!cmd) {
        cmd = Gpu::i().queue(request.queue).begin("Upload");
    }
    if (!request.is_new) {
        finishCopies(recording);  // One of them could be into the same buffer or image.
    }

    if (request.buffer) {
        if (!request.is_new) {
            const vk::MemoryBarrier2 before{
                .srcStageMask = Stage::eAllCommands,
                .srcAccessMask = ANY_ACCESS,
                .dstStageMask = Stage::eCopy,
                .dstAccessMask = Access::eTransferWrite,
            };
            cmd.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &before});
        }
        const vk::BufferCopy2 copy{.srcOffset = space.offset, .dstOffset = request.offset, .size = request.regions.front().bytes};
        cmd.copyBuffer2({.srcBuffer = space.buffer, .dstBuffer = request.buffer, .regionCount = 1, .pRegions = &copy});
        return;
    }

    copies_.clear();
    u64 offset = space.offset;
    for (const auto& region : request.regions) {
        copies_.push_back({
            .bufferOffset = offset,
            .imageSubresource = {request.aspect, region.mip, region.layer, region.layers},
            .imageOffset = {as<i32>(region.offset.x), as<i32>(region.offset.y), 0},
            .imageExtent = {region.extent.x, region.extent.y, 1},
        });
        offset += alignUp(region.bytes, ALIGNMENT);
    }
    const auto& first = request.regions.front();
    vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = request.is_new ? Stage::eNone : Stage::eAllCommands,
        .srcAccessMask = request.is_new ? Access::eNone : ANY_ACCESS,
        .dstStageMask = Stage::eCopy,
        .dstAccessMask = Access::eTransferWrite,
        .oldLayout = request.is_new ? vk::ImageLayout::eUndefined : Image::UPLOADED,
        .newLayout = vk::ImageLayout::eTransferDstOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = request.image,
        .subresourceRange = {request.aspect, first.mip, as<u32>(request.regions.size()), first.layer, first.layers},
    };
    cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    cmd.copyBufferToImage2({
        .srcBuffer = space.buffer,
        .dstImage = request.image,
        .dstImageLayout = vk::ImageLayout::eTransferDstOptimal,
        .regionCount = as<u32>(copies_.size()),
        .pRegions = copies_.data(),
    });
    barrier.srcStageMask = Stage::eCopy;
    barrier.srcAccessMask = Access::eTransferWrite;
    barrier.dstStageMask = Stage::eAllCommands;
    barrier.dstAccessMask = ANY_ACCESS;
    barrier.oldLayout = vk::ImageLayout::eTransferDstOptimal;
    barrier.newLayout = Image::UPLOADED;
    recording.done.push_back(barrier);
}

void Uploader::finishCopies(Recording& recording) {
    // One barrier for all of them. With one for each, no two copies could run at the same time.
    const vk::MemoryBarrier2 buffers{
        .srcStageMask = Stage::eCopy,
        .srcAccessMask = Access::eTransferWrite,
        .dstStageMask = Stage::eAllCommands | Stage::eHost,  // The CPU can read a buffer with BufferCI::readback.
        .dstAccessMask = ANY_ACCESS,
    };
    recording.cmd.pipelineBarrier2({
        .memoryBarrierCount = 1,
        .pMemoryBarriers = &buffers,
        .imageMemoryBarrierCount = as<u32>(recording.done.size()),
        .pImageMemoryBarriers = recording.done.data(),
    });
    recording.done.clear();
}

bool Uploader::submit() {
    if (batch_.last_id == 0) {
        return true;
    }
    GpuPoint after;
    {
        std::scoped_lock lock(mutex_);
        after = arrived_transfer_;  // Parts can go into something that came over the other queue.
        batch_.ring_end = ring_end_;
    }
    for (const auto id : {QueueId::GRAPHICS, QueueId::TRANSFER}) {
        auto& recording = recordings_.at(std::to_underlying(id));
        if (recording.cmd) {
            finishCopies(recording);
            const auto point_r = Gpu::i().queue(id).submit({.cmds = {&recording.cmd, 1}, .after = {&after, 1}});
            if (!point_r) {
                return false;
            }
            batch_.points.at(std::to_underlying(id)) = *point_r;
            recording.cmd = nullptr;
        }
    }
    {
        std::scoped_lock lock(mutex_);
        submitted_ = batch_.last_id;
        for (usize i = 0; i < QUEUE_COUNT; ++i) {
            if (const auto& point = batch_.points.at(i); point.value > 0) {
                submitted_points_.at(i) = point;
            }
        }
        batches_.push_back(std::exchange(batch_, {}));
    }
    submitted_cv_.notify_all();
    return true;
}

bool Uploader::waitFor(u64 id) {
    while (true) {
        {
            std::scoped_lock lock(mutex_);
            collect();
            if (stop_) {
                return false;
            }
            if (arrived_ >= id) {
                return true;
            }
        }
        if (!submit()) {  // It could be in this batch.
            return false;
        }
        Points points;
        {
            std::scoped_lock lock(mutex_);
            if (!batches_.empty()) {
                points = batches_.front().points;
            }
        }
        for (const auto& point : points) {
            // Only for a moment, because the program may want to end while the card hangs.
            if (Gpu::i().wait(point, 100ms) == Result::DEVICE_LOST) {
                return false;
            }
        }
    }
}
}  // namespace mle
