#pragma once

// The only file that includes the Vulkan headers, so that every file sees them with the same settings.
#define VK_NO_PROTOTYPES
#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#define VULKAN_HPP_ENABLE_DYNAMIC_LOADER_TOOL 0  // SDL loads the library.
#define VULKAN_HPP_NO_EXCEPTIONS
#define VULKAN_HPP_ASSERT_ON_RESULT(expr) ((void)0)  // The caller gets the result.
// Structs are filled with designated initialisers. Without the rest the header compiles in half of the time.
#define VULKAN_HPP_NO_CONSTRUCTORS
#define VULKAN_HPP_NO_SETTERS
#define VULKAN_HPP_NO_SMART_HANDLE
#define VULKAN_HPP_NO_SPACESHIP_OPERATOR
#include <vulkan/vulkan.hpp>

#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include <vk_mem_alloc.h>

#include <source_location>
#include <string>
#include <utility>

#include "mle/core/Assert.h"

namespace mle {
/// TIMEOUT, DEVICE_LOST and ALLOCATION_FAILED keep their meaning. Any other error is NOK.
[[nodiscard]] constexpr Result toResult(vk::Result res) {
    switch (res) {
        case vk::Result::eSuccess:
            return Result::OK;
        case vk::Result::eTimeout:
            return Result::TIMEOUT;
        case vk::Result::eErrorDeviceLost:
            return Result::DEVICE_LOST;
        case vk::Result::eErrorOutOfHostMemory:
        case vk::Result::eErrorOutOfDeviceMemory:
        case vk::Result::eErrorTooManyObjects:
            return Result::ALLOCATION_FAILED;
        default:
            return Result::NOK;
    }
}

/// For the player, when Vulkan does not work.
constexpr auto DRIVER_ADVICE = "Please install the newest driver for your graphics card.";

/// Like 1.3.280
[[nodiscard]] inline std::string versionText(u32 version) {
    return fmt::format("{}.{}.{}", vk::apiVersionMajor(version), vk::apiVersionMinor(version), vk::apiVersionPatch(version));
}

/// Ends the program after an error. For calls that fail only when the computer has no memory left.
inline void check(vk::Result res, const std::source_location& loc = std::source_location::current()) {
    if (res != vk::Result::eSuccess) {
        crash(fmt::format("Vulkan call failed: {}", vk::to_string(res)), loc);
    }
}

/// The value of such a call.
template <typename T>
[[nodiscard]] T unwrap(vk::ResultValue<T>&& r, const std::source_location& loc = std::source_location::current()) {
    check(r.result, loc);
    return std::move(r.value);
}
}  // namespace mle
