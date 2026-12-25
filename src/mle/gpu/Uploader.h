#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "Buffer.h"
#include "Image.h"

namespace mle {
/// A rectangle in one mip and layer of an image. In compressed images it consists of whole blocks.
struct ImagePart {
    u32 mip = 0;
    u32 layer = 0;
    vec2u offset{};
    vec2u extent{};
};

/// The part of Gpu behind Gpu::upload().
///
/// A thread writes the data into a ring of memory that the card can read, and the card copies it from there. New buffers and images, and unused
/// parts of buffers, go over the queue for uploads: no frame uses them yet, so nothing has to wait. Other parts of older ones go over the
/// graphics queue, between two frames.
class Uploader final {
  public:
    MLE_NO_COPY_MOVE(Uploader)

    explicit Uploader(BufferHnd ring);
    /// Drops what is not on its way yet.
    ~Uploader();

    // Any thread. The caller has checked that the data fits.
    void addNew(Buffer& to, Bytes data);
    void addNew(Image& to, Bytes data);
    UploadId addUnused(Buffer& to, u64 offset, Bytes data);
    UploadId add(Buffer& to, u64 offset, Bytes data);
    UploadId add(Image& to, const ImagePart& part, Bytes data);

    /// Blocks until everything so far has arrived. Work that uses it has to run after the point.
    Expected<GpuPoint> wait(std::chrono::nanoseconds timeout);

    /// Makes what has arrived ready. The frame that uses it has to run after the point. Render thread.
    GpuPoint makeReady();
    [[nodiscard]] bool ready(UploadId id) const { return id.value <= ready_.load(std::memory_order_acquire); }
    /// Not everything is ready.
    [[nodiscard]] bool busy() {
        const std::scoped_lock lock(mutex_);
        return !ready({added_});
    }

  private:
    using Points = std::array<GpuPoint, QUEUE_COUNT>;

    /// A piece of the data, and where it goes in an image
    struct Region {
        u64 bytes = 0;
        u32 mip = 0;
        u32 layer = 0;
        u32 layers = 1;
        vec2u offset{};
        vec2u extent{};
    };
    struct Request {
        Bytes data;
        std::vector<Region> regions;  // One after the other in the data
        vk::Buffer buffer{};          // Either this
        u64 offset = 0;
        vk::Image image{};  // or that
        vk::ImageAspectFlags aspect{};
        QueueId queue = QueueId::GRAPHICS;
        bool is_new = false;
        u64 after = 0;  // An upload over the other queue that has to arrive first
        u64 id = 0;
    };
    struct Recording {
        vk::CommandBuffer cmd;
        std::vector<vk::ImageMemoryBarrier2> done;  // Images that are only waiting for the end of their copy
    };
    /// What is submitted together
    struct Batch {
        u64 last_id = 0;
        u64 bytes = 0;
        u64 ring_end = 0;
        Points points;
    };
    struct Space {
        vk::Buffer buffer;
        u64 offset = 0;
        u8* cpu = nullptr;
    };

    [[nodiscard]] static QueueId queueForNew(const Image& image);
    UploadId push(Request request, std::atomic<u64>& last_upload);

    /// Takes back the memory of what has arrived. Needs the lock.
    void collect();

    // Only on the upload thread, which ends when one of them returns nothing: the program stops, or the card is lost.
    void run();
    bool copy(Request& request);
    std::optional<Space> reserve(u64 size);
    void record(const Request& request, const Space& space);
    static void finishCopies(Recording& recording);
    bool submit();
    bool waitFor(u64 id);

  private:
    BufferHnd ring_;
    // Only for the upload thread
    BufferHnd big_;  // Instead of the ring, for an upload that does not fit into it
    Batch batch_;
    std::array<Recording, QUEUE_COUNT> recordings_;
    std::vector<vk::BufferImageCopy2> copies_;

    std::mutex mutex_;  // For everything below
    std::condition_variable work_cv_;
    std::condition_variable submitted_cv_;
    std::vector<Request> requests_;
    std::deque<Batch> batches_;  // On their way, oldest first
    // Places in the ring only grow. The rest of a division by its size is the offset.
    u64 ring_begin_ = 0;
    u64 ring_end_ = 0;
    u64 added_ = 0;      // Newest upload
    u64 submitted_ = 0;  // Newest one that is on its way
    u64 arrived_ = 0;    // This one has arrived, and everything before it.
    Points submitted_points_;
    GpuPoint arrived_transfer_;
    bool stop_ = false;
    bool ended_ = false;  // Nothing is uploaded any more.

    std::atomic<u64> ready_ = 0;
    std::thread thread_;
};
}  // namespace mle
