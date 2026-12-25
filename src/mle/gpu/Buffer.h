#pragma once

#include <atomic>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <type_traits>

#include "Types.h"
#include "Vulkan.h"

namespace mle {
struct BufferCI {
    std::string name;  ///< For debuggers, bug reports and error messages.
    u64 size = 0;
    /// The card writes and the CPU reads through data(), once the GpuPoint of the work is over. The work ends with a barrier to eHost and eHostRead.
    bool readback = false;
};

/// Memory for shaders, indices, indirect draws and uniforms. Only the card can access it. Gpu::upload() fills it, and GpuFrame::alloc()
/// has memory that the CPU can write.
///
/// It can be destroyed at any time and on any thread: the memory stays until the card has finished the frames that use it.
class Buffer final {
  public:
    MLE_NO_COPY_MOVE(Buffer)
    ~Buffer();

    [[nodiscard]] const std::string& name() const { return ci_.name; }
    [[nodiscard]] u64 size() const { return ci_.size; }
    [[nodiscard]] vk::Buffer vk() const { return buffer_; }
    [[nodiscard]] vk::DeviceAddress address() const { return address_; }
    /// Only with .readback, else null.
    [[nodiscard]] const u8* data() const { return ci_.readback ? mapped_ : nullptr; }
    /// The first upload has arrived. Changes only in Gpu::beginFrame(). Without an upload it is always true.
    [[nodiscard]] bool ready() const;

    /// Frees the memory at once. Only when the card is certain not to use it any more.
    static void destroyNow(std::unique_ptr<Buffer> buffer);

  private:
    friend class Gpu;
    friend class GpuFrame;
    friend class Uploader;

    enum class Kind : u8 {
        GPU,       // Memory of the card
        READBACK,  // Memory of the CPU, which reads it
        FRAME,     // Written by the CPU and read by shaders
        STAGING,   // Written by the CPU, only copied from
    };
    static Expected<std::unique_ptr<Buffer>> create(const BufferCI& ci, Kind kind);

    explicit Buffer(const BufferCI& ci) :
        ci_(ci) {}

  private:
    BufferCI ci_;
    vk::Buffer buffer_;
    VmaAllocation allocation_ = nullptr;
    u8* mapped_ = nullptr;
    vk::DeviceAddress address_ = 0;

    UploadId first_upload_;
    std::atomic<u64> last_upload_ = 0;  // Still writes to it
};
using BufferHnd = std::unique_ptr<Buffer>;

/// Copies an array, vector or span of plain values, for an upload.
template <std::ranges::contiguous_range R>
    requires std::is_trivially_copyable_v<std::ranges::range_value_t<R>>
[[nodiscard]] Bytes toBytes(const R& values) {
    const std::span all{values};
    const auto* begin = rAs<const u8*>(all.data());
    return {begin, begin + all.size_bytes()};
}
}  // namespace mle
