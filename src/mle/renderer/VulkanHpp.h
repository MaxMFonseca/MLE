#pragma once

// The only place that includes the Vulkan headers, so that every file sees them with the same settings.
#define VULKAN_HPP_ASSERT(expr) ((void)0)
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#define VULKAN_HPP_NO_EXCEPTIONS

#include <vk_mem_alloc.h>

#include <vulkan/vulkan.hpp>
