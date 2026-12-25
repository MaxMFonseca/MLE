#pragma once

#include "mle/core/Assert.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
/// The CPU prepares a frame while the graphics card still draws the one before.
constexpr u32 FRAMES_IN_FLIGHT = 2;

enum class QueueId : u8 {
    GRAPHICS,  ///< Draws, computes and copies.
    TRANSFER,  ///< Only copies, at the same time. Uploads use it on cards that have one.
};
constexpr usize QUEUE_COUNT = 2;

/// A moment in the work of a queue: the end of a submit. The one with value 0 is always over.
struct GpuPoint {
    QueueId queue = QueueId::GRAPHICS;
    u64 value = 0;
};

/// An upload that is on its way. Gpu::ready() tells when it has arrived. The empty one always has.
struct UploadId {
    u64 value = 0;
};

/// The number of an image for shaders that read it: Image::tex(). 0 is a magenta checker.
using TexId = u32;
/// The number of an image for compute shaders that write it: Image::img(). What is written to 0 is gone.
using ImgId = u32;

/// Shaders rely on it that the addresses they get are multiples of this.
constexpr u64 ADDRESS_ALIGNMENT = 16;

/// The address of one or more T in memory of the card, for structs that shaders read. MLE_PTR in mle/shaders/shared.h gives it a name that
/// works in both languages.
template <typename T>
struct GpuPtr {
    u64 address;  // Random until it gets a value, like the other fields of these structs

    GpuPtr() = default;
    // Implicit on purpose: Buffer::address() does not know what is in the buffer.
    GpuPtr(u64 a) :  // NOLINT(google-explicit-constructor)
        address(a) {
        MLE_ASSERT(a % ADDRESS_ALIGNMENT == 0, "0x{:x} is no multiple of {}", a, ADDRESS_ALIGNMENT);
    }
    operator u64() const { return address; }  // NOLINT(google-explicit-constructor)
};

/// The next multiple of alignment, or the value itself.
constexpr u64 alignUp(u64 value, u64 alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

/// "All of the rest" for ranges.
constexpr u32 ALL = max<u32>();
}  // namespace mle
