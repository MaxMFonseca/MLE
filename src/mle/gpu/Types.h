#pragma once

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

/// The next multiple of alignment, or the value itself.
constexpr u64 alignUp(u64 value, u64 alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

/// "All of the rest" for ranges.
constexpr u32 ALL = max<u32>();
}  // namespace mle
