#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Format.h"

namespace mle {
struct GpuFeatures {
    vk::PhysicalDeviceFeatures2 core;
    vk::PhysicalDeviceVulkan11Features v11;
    vk::PhysicalDeviceVulkan12Features v12;
    vk::PhysicalDeviceVulkan13Features v13;

    /// Links the structs for Vulkan. A copy has to do it again.
    vk::PhysicalDeviceFeatures2& chain();
};

/// What a graphics card and its driver can do. Plain data, so tests can make up their own.
struct GpuCard {
    vk::PhysicalDevice vk;
    vk::PhysicalDeviceProperties props;  ///< Name, version and limits
    vk::PhysicalDeviceVulkan11Properties props11;
    vk::PhysicalDeviceVulkan12Properties props12;
    vk::PhysicalDeviceVulkan13Properties props13;
    vk::PhysicalDeviceMemoryProperties memory;
    GpuFeatures features;
    std::array<vk::FormatFeatureFlags2, FMT_COUNT> formats;  ///< What images of a format can be used for
    std::vector<std::string> extensions;
    std::vector<vk::QueueFamilyProperties> families;
    std::optional<u32> graphics_family;  ///< Draws, computes and shows pictures in the window, if there is one.
    std::optional<u32> transfer_family;  ///< Only copies, at the same time as the other one.

    [[nodiscard]] std::string_view name() const { return props.deviceName; }
    [[nodiscard]] bool has(std::string_view extension) const;
    /// Memory on the card itself.
    [[nodiscard]] u64 videoMemory() const;
};

/// Things that make the engine better but are not needed.
struct GpuExtras {
    bool memory_budget = false;          ///< VK_EXT_memory_budget: the system says how much memory it leaves to us.
    bool swapchain_maintenance = false;  ///< VK_EXT_swapchain_maintenance1: resizing the window without waiting for the card.
    bool device_fault = false;           ///< VK_EXT_device_fault: details after a DEVICE_LOST.
    bool calibrated_timestamps = false;  ///< VK_EXT_calibrated_timestamps: GPU times on the clock of the CPU.
    bool buffer_marker = false;          ///< VK_AMD_buffer_marker: after a DEVICE_LOST we know which pass was the last one. NVIDIA has it too.
    bool wide_lines = false;
    bool float16 = false;  ///< Half floats in shader code. The GTX 10 series only stores them.
};

/// All cards of the computer.
[[nodiscard]] std::vector<GpuCard> readCards(vk::Instance instance, bool headless);

/// What the engine needs and this card does not have. Empty: the engine runs on it.
[[nodiscard]] std::vector<std::string> missing(const GpuCard& card);
[[nodiscard]] GpuExtras extras(const GpuCard& card);

/// The best card the engine runs on, or null. Real graphics cards win, then the one with more memory.
/// With a part of a name, a card that has it wins over better ones.
/// The processor can draw too, but far too slowly for a game: it only counts when software is true or when it is named.
[[nodiscard]] const GpuCard* bestCard(std::span<const GpuCard> cards, std::string_view name = {}, bool software = false);
/// Tells a player why there is no such card.
[[nodiscard]] std::string whyNoCard(std::span<const GpuCard> cards);

/// Everything above as text, for bug reports.
[[nodiscard]] std::string describe(const GpuCard& card);

/// Turns on what the engine needs, and the extras.
[[nodiscard]] vk::ResultValue<vk::Device> createDevice(const GpuCard& card, const GpuExtras& extras, bool headless);
}  // namespace mle
