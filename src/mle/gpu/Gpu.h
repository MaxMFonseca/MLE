#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Buffer.h"
#include "Card.h"
#include "Frame.h"
#include "Heap.h"
#include "Image.h"
#include "Queue.h"
#include "Uploader.h"
#include "VulkanInstance.h"
#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Service.h"

namespace mle {
/// The graphics card: its memory, its queues and the frames.
///
/// auto mesh_r = gpu.upload(BufferCI{.name = "Goblin"}, std::move(bytes));  // On any thread. Draw it when it is ready().
///
/// check(gpu.beginFrame());
/// auto& frame = gpu.frame();
/// const auto goblins = frame.alloc<Goblin>(count);
/// Commands cmd{frame.cmd()};
/// ...
/// const auto point_r = gpu.endFrame();
class Gpu final {
    MLE_SERVICE(Gpu)

  public:
    struct CreateInfo {
        std::string app = "MLE";                   ///< Name of the game, for drivers and debuggers.
        bool headless = false;                     ///< Without a window. Otherwise Window has to run.
        Validation validation = Validation::AUTO;  ///< See takeValidationMessages().
        std::string device{};                      ///< Part of the name of the card to use. Empty: what the setting gpu.device says.
    };
    using CI = CreateInfo;

    /// Fails when the computer has no card with everything the engine needs.
    Result init(const CI& ci);
    void shutdown();
    /// Why the last init() failed, in words for the player.
    [[nodiscard]] static const std::string& error() { return error_; }

    // Buffers and images. Any thread. What went wrong is in the log: an impossible size or format, or no memory.

    Expected<BufferHnd> create(const BufferCI& ci);
    Expected<ImageHnd> create(const ImageCI& ci);
    /// For an image of somebody else, like the pictures of a window. Only the views are ours.
    [[nodiscard]] ImageHnd wrap(const ImageCI& ci, vk::Image image) const;

    // Uploads. Any thread. They return at once, take any amount of data, and nothing gets lost. The data is moved, not copied.

    /// A new buffer. It is as large as the data when ci has no size.
    Expected<BufferHnd> upload(BufferCI ci, Bytes data);
    /// A new image. The data has all mips and layers, in the order of imageBytes(). Some cards take no more than 2 GB of it.
    Expected<ImageHnd> upload(const ImageCI& ci, Bytes data);
    /// Into a part of a buffer or image. Until it is ready(), a frame sees the old or the new content, but never a mix.
    /// The image has to be in the layout Image::UPLOADED. One from create() is not: upload an empty one whole first.
    Expected<UploadId> upload(Buffer& to, u64 offset, Bytes data);
    Expected<UploadId> upload(Image& to, const ImagePart& part, Bytes data);
    /// Into a part of a buffer that nothing on the card uses: it is new, or what was there is gone since a function given to retire(). So it can go
    /// over the queue for uploads, and no frame waits for it. Until it is ready(), nobody may upload() into the same place.
    Expected<UploadId> uploadUnused(Buffer& to, u64 offset, Bytes data);
    /// It has arrived. Changes only in beginFrame(), so one frame sees one state.
    [[nodiscard]] bool ready(UploadId id) const { return uploader_->ready(id); }
    /// Some uploads are not ready(), so frames have to go on.
    [[nodiscard]] bool uploading() const { return uploader_->busy(); }
    /// Blocks until all uploads so far have arrived. For loading without frames: work that uses them has to run after the point.
    Expected<GpuPoint> waitUploads(std::chrono::nanoseconds timeout = PATIENCE);

    // Frames. Render thread.

    /// Waits until the card has finished the frame before the last one. After a TIMEOUT nothing has changed, and it can be called again.
    /// Only here uploads become ready and old memory is freed, so frames have to go on without a picture too, like in a minimised window.
    /// In the end it runs the jobs of JobLane::RENDER, which can use frame(). When the card is lost, the renderer runs them without one.
    Result beginFrame(std::chrono::nanoseconds timeout = PATIENCE);
    /// The number of the last frame that the card has got
    [[nodiscard]] u64 lastSubmittedFrame() const { return frame_submitted_; }
    /// The one between beginFrame() and endFrame().
    [[nodiscard]] GpuFrame& frame();
    /// The semaphores are for the window: when its next picture is free, and when the frame is done and can be shown.
    Expected<GpuPoint> endFrame(std::span<const vk::SemaphoreSubmitInfo> wait = {}, std::span<const vk::SemaphoreSubmitInfo> signal = {});

    // Any thread.

    /// Calls destroy when the card has finished all work that can use an object now: every frame so far, the open one too, and the uploads up
    /// to this one. Buffer and Image do it by themselves. destroy runs in beginFrame() or shutdown(), so it may only use what exists then.
    void retire(std::move_only_function<void()> destroy, UploadId upload = {});

    /// TRANSFER only exists when uploadQueue() says so.
    [[nodiscard]] GpuQueue& queue(QueueId id = QueueId::GRAPHICS) {
        const auto& ret = queues_.at(std::to_underlying(id));
        MLE_CHECK(ret != nullptr, "this card has no queue for uploads");
        return *ret;
    }
    [[nodiscard]] QueueId uploadQueue() const { return queues_.back() ? QueueId::TRANSFER : QueueId::GRAPHICS; }
    [[nodiscard]] bool done(const GpuPoint& point) { return queue(point.queue).done(point.value); }
    /// OK, TIMEOUT or DEVICE_LOST
    Result wait(const GpuPoint& point, std::chrono::nanoseconds timeout = PATIENCE) { return queue(point.queue).wait(point.value, timeout); }

    [[nodiscard]] vk::Instance instance() const { return vulkan_->vk(); }
    [[nodiscard]] vk::Device device() const { return device_; }
    [[nodiscard]] const GpuCard& card() const { return card_; }
    [[nodiscard]] const GpuExtras& extras() const { return extras_; }
    /// The numbers of images and the layout of pipelines. Commands and Pipelines use it.
    [[nodiscard]] Heap& heap() { return *heap_; }

    struct Memory {
        u64 used = 0;       ///< By our buffers and images
        u64 on_card = 0;    ///< By the whole program, in the memory of the card
        u64 reserve = 0;    ///< The part of on_card that is free for new buffers and images. Memory comes in large blocks.
        u64 available = 0;  ///< What the system gives the program of that memory. Using more is slow.
    };
    [[nodiscard]] Memory memory() const;

    /// Debuggers and the validation layer show the name.
    template <typename T>
    void setName(T handle, const std::string& name) const {
        setName(T::objectType, rAs<u64>(static_cast<typename T::CType>(handle)), name);
    }
    /// Labels in command buffers are possible.
    [[nodiscard]] bool debugUtils() const { return vulkan_->debugUtils(); }

    /// Turns the error of a Vulkan call into a Result. After eErrorDeviceLost the card is lost.
    Result failed(vk::Result res);
    /// All work fails with DEVICE_LOST, and only shutdown() is left.
    [[nodiscard]] bool lost() const { return lost_.load(std::memory_order_relaxed); }

  private:
    friend class Buffer;
    friend class GpuQueue;
    friend class Image;

    static constexpr std::chrono::nanoseconds PATIENCE = 10s;

    /// Returns why it does not work, or nothing.
    std::string start(const CI& ci);
    /// Returns a line that says where the file is, or nothing when it cannot be written.
    std::string writeReport() const;
    /// Nobody can go on after this error. Logs it, with what the driver knows, and always returns DEVICE_LOST.
    Result lose(vk::Result why);
    [[nodiscard]] std::string faultReport() const;

    [[nodiscard]] VmaAllocator allocator() const { return allocator_; }
    /// The queues that share buffers and images
    [[nodiscard]] std::span<const u32> families() const { return families_; }
    void setName(vk::ObjectType type, u64 handle, const std::string& name) const;

    /// Destroys what nothing uses any more, or everything.
    void collect(bool everything);

  private:
    static inline std::string error_;

    CVar<std::string> device_setting_{"gpu.device", "", "Part of the name of the graphics card to use, after a restart. Empty: the best", {.saved = true}};
    CVar<bool> software_setting_{"gpu.software", false, "Lets the processor draw when there is no graphics card, which is very slow. After a restart"};
    CVar<bool> validation_setting_{"gpu.validation", IS_DEBUG_BUILD, "Checks every Vulkan call, after a restart. Needs the Vulkan SDK"};
    CVar<u32> ring_setting_{"gpu.upload_ring_mb", 64, "Memory for data on its way to the card, after a restart", {.min = 1, .max = 1024}};
    ConCmd report_cmd_{"gpu.report", "Writes all about the graphics cards to gpu_report.txt in the user folder",
                       [this](const ConArgs&) { (void)writeReport(); }};

    std::unique_ptr<VulkanInstance> vulkan_;
    std::vector<GpuCard> cards_;
    GpuCard card_;
    GpuExtras extras_;
    vk::Device device_;
    std::atomic<bool> lost_ = false;
    VmaAllocator allocator_ = nullptr;
    std::vector<u32> families_;
    std::array<std::unique_ptr<GpuQueue>, QUEUE_COUNT> queues_;

    std::array<GpuFrame, FRAMES_IN_FLIGHT> frames_;
    std::atomic<u64> frame_number_ = 1;  // Of the open frame, or the next one
    u64 frame_submitted_ = 0;            // The last one that the card has got
    u64 frames_done_ = 0;                // The card has finished this one and all before it.
    bool frame_open_ = false;
    GpuPoint uploads_;  // The open frame can use what has arrived until here.

    struct Retired {
        std::move_only_function<void()> destroy;
        u64 frame = 0;
        UploadId upload;
    };
    std::mutex retired_mutex_;
    std::vector<Retired> retired_;
    std::vector<Retired> dead_;  // For collect(), so it does not need new memory every time

    std::unique_ptr<Uploader> uploader_;
    std::unique_ptr<Heap> heap_;
};
}  // namespace mle
