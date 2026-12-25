#include "Frame.h"

#include <algorithm>

#include "Gpu.h"
#include "mle/core/Threads.h"

namespace mle {
GpuFrame::Place GpuFrame::allocBytes(u64 bytes) {
    MLE_ASSERT_THREAD(RENDER);
    constexpr u64 FIRST_SIZE = u64{4} << 20U;
    bytes = std::max<u64>(bytes, 1);
    u64 offset = alignUp(used_, ALIGNMENT);
    if (!memory_ || offset + bytes > memory_->size()) {
        // The old buffer stays until the card has finished this frame, with everything that is in it. The next frames only use the new one.
        const u64 size = std::max(bytes, memory_ ? memory_->size() * 2 : FIRST_SIZE);
        memory_ = unwrap(Buffer::create({.name = "Frame memory", .size = size}, Buffer::Kind::FRAME));
        offset = 0;
    }
    used_ = offset + bytes;
    return {.buffer = memory_.get(), .offset = offset};
}
}  // namespace mle
