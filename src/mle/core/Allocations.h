#pragma once

#include "Consts.h"

// Sanitizers bring their own memory allocator.
#if defined(MLE_IS_DEBUG_BUILD) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#if defined(__has_feature)
#if !__has_feature(address_sanitizer) && !__has_feature(thread_sanitizer) && !__has_feature(memory_sanitizer)
#define MLE_COUNTS_ALLOCATIONS
#endif
#else
#define MLE_COUNTS_ALLOCATIONS
#endif
#endif

namespace mle {
#ifdef MLE_COUNTS_ALLOCATIONS
constexpr bool COUNTS_ALLOCATIONS = true;
#else
constexpr bool COUNTS_ALLOCATIONS = false;
#endif

/// How often the calling thread has asked for memory. Debug builds only, otherwise it stays 0.
[[nodiscard]] u32 threadAllocations();
}  // namespace mle
