#include "mle/gpu/Vulkan.h"

// The code of VMA, with our settings from Vulkan.h.
#define VMA_ASSERT(expr) MLE_ASSERT(expr)
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>
