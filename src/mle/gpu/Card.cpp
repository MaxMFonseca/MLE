#include "Card.h"

#include <SDL3/SDL_vulkan.h>
#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <ranges>
#include <tuple>

#include "mle/utils/String.h"
#include "mle/utils/Utils.h"

namespace mle {
namespace {
struct FeatureNeed {
    const char* name;
    vk::Bool32& (*in)(GpuFeatures& features);
};
struct LimitNeed {
    const char* name;
    u32 (*of)(const GpuCard& card);
    u32 min;
};
struct FormatNeed {
    Fmt format;
    vk::FormatFeatureFlags2 features;
    const char* text;
};
// Macros, because the name of a member is needed as text too.
#define FEATURE(part, member) FeatureNeed(#member, [](GpuFeatures& f) -> vk::Bool32& { return f.part.member; })
#define LIMIT(part, member, min) LimitNeed(#member, [](const GpuCard& c) -> u32 { return c.part.member; }, min)

constexpr std::array FEATURES = {
    FEATURE(core.features, samplerAnisotropy),
    FEATURE(core.features, textureCompressionBC),
    FEATURE(core.features, independentBlend),
    FEATURE(core.features, depthClamp),
    FEATURE(core.features, fillModeNonSolid),  // Wireframes
    FEATURE(core.features, multiDrawIndirect),
    FEATURE(core.features, drawIndirectFirstInstance),
    FEATURE(core.features, shaderSampledImageArrayDynamicIndexing),
    FEATURE(core.features, shaderStorageImageArrayDynamicIndexing),
    FEATURE(core.features, shaderStorageImageWriteWithoutFormat),
    FEATURE(core.features, shaderStorageImageExtendedFormats),
    FEATURE(v11, shaderDrawParameters),
    FEATURE(v11, storageBuffer16BitAccess),
    FEATURE(v11, uniformAndStorageBuffer16BitAccess),
    FEATURE(v12, storageBuffer8BitAccess),
    FEATURE(v12, uniformAndStorageBuffer8BitAccess),
    FEATURE(v12, descriptorIndexing),
    FEATURE(v12, runtimeDescriptorArray),
    FEATURE(v12, shaderSampledImageArrayNonUniformIndexing),
    FEATURE(v12, descriptorBindingSampledImageUpdateAfterBind),
    FEATURE(v12, descriptorBindingStorageImageUpdateAfterBind),
    FEATURE(v12, descriptorBindingUpdateUnusedWhilePending),
    FEATURE(v12, descriptorBindingPartiallyBound),
    FEATURE(v12, scalarBlockLayout),
    FEATURE(v12, bufferDeviceAddress),
    FEATURE(v12, timelineSemaphore),
    FEATURE(v12, hostQueryReset),
    FEATURE(v12, drawIndirectCount),
    FEATURE(v13, synchronization2),
    FEATURE(v13, dynamicRendering),
    FEATURE(v13, maintenance4),
    FEATURE(v13, robustImageAccess),  // Beyond the edge of an image, shaders read black and write nothing.
    // What `discard` in a shader becomes: the first one in newer compilers, and the second one in older ones.
    FEATURE(v13, shaderDemoteToHelperInvocation),
    FEATURE(v13, shaderTerminateInvocation),
};

constexpr std::array LIMITS = {
    LIMIT(props.limits, maxImageDimension2D, 8192),
    LIMIT(props.limits, maxColorAttachments, 8),
    // Indirect light, see cascade.comp.
    LIMIT(props.limits, maxComputeWorkGroupInvocations, 256),
    LIMIT(props.limits, maxComputeWorkGroupSize[0], 256),
    LIMIT(props.limits, maxComputeSharedMemorySize, 24'576),
    LIMIT(props12, maxPerStageDescriptorUpdateAfterBindSampledImages, 65'536),
    LIMIT(props12, maxPerStageDescriptorUpdateAfterBindStorageImages, 65'536),
};

// Vulkan and the features above promise everything else that Format.h says.
constexpr std::array FORMATS = {
    FormatNeed{Fmt::R11G11B10F, vk::FormatFeatureFlagBits2::eColorAttachmentBlend, "R11G11B10F colors with blending"},
    FormatNeed{Fmt::D32F, vk::FormatFeatureFlagBits2::eDepthStencilAttachment | vk::FormatFeatureFlagBits2::eSampledImageFilterLinear,
               "D32F depth with linear filtering"},
};

/// Which of two cards is the better kind.
int rank(vk::PhysicalDeviceType type) {
    switch (type) {
        case vk::PhysicalDeviceType::eDiscreteGpu:
            return 3;
        case vk::PhysicalDeviceType::eIntegratedGpu:
            return 2;
        case vk::PhysicalDeviceType::eCpu:
            return 0;  // The processor pretends to be a graphics card.
        default:
            return 1;
    }
}

void readFamilies(GpuCard& card, vk::Instance instance, bool headless) {
    using enum vk::QueueFlagBits;
    // Queues for video can copy as well, but nobody expects a game to use them for it.
    constexpr auto OTHER_WORK = eGraphics | eCompute | eVideoDecodeKHR | eVideoEncodeKHR | eOpticalFlowNV;

    card.families = card.vk.getQueueFamilyProperties();
    for (u32 i = 0; i < card.families.size(); ++i) {
        const auto flags = card.families[i].queueFlags;
        const bool draws = (flags & (eGraphics | eCompute)) == (eGraphics | eCompute);
        const auto shows = [&] { return card.has(vk::KHRSwapchainExtensionName) && SDL_Vulkan_GetPresentationSupport(instance, card.vk, i); };
        if (!card.graphics_family && draws && (headless || shows())) {
            card.graphics_family = i;
        }
        if (!card.transfer_family && (flags & eTransfer) && !(flags & OTHER_WORK)) {
            card.transfer_family = i;
        }
    }
}

GpuCard readCard(vk::PhysicalDevice device, vk::Instance instance, bool headless) {
    GpuCard card;
    card.vk = device;
    card.props = device.getProperties();
    card.memory = device.getMemoryProperties();
    for (const auto& extension : unwrap(device.enumerateDeviceExtensionProperties())) {
        card.extensions.emplace_back(extension.extensionName);
    }
    readFamilies(card, instance, headless);
    if (card.props.apiVersion < vk::ApiVersion13) {
        return card;  // It does not know the questions below, and the version is what is missing.
    }

    card.props12.pNext = &card.props13;
    card.props11.pNext = &card.props12;
    vk::PhysicalDeviceProperties2 props{.pNext = &card.props11};
    device.getProperties2(&props);
    card.props11.pNext = nullptr;
    card.props12.pNext = nullptr;  // The card is copied and moved.
    device.getFeatures2(&card.features.chain());
    for (usize i = 0; i < FMT_COUNT; ++i) {
        vk::FormatProperties3 format_props;
        vk::FormatProperties2 format_props2{.pNext = &format_props};
        device.getFormatProperties2(fmtInfo(as<Fmt>(i)).vk, &format_props2);
        card.formats.at(i) = format_props.optimalTilingFeatures;
    }
    return card;
}
}  // namespace

vk::PhysicalDeviceFeatures2& GpuFeatures::chain() {
    core.pNext = &v11;
    v11.pNext = &v12;
    v12.pNext = &v13;
    v13.pNext = nullptr;
    return core;
}

bool GpuCard::has(std::string_view extension) const {
    return std::ranges::contains(extensions, extension);
}

u64 GpuCard::videoMemory() const {
    u64 ret = 0;
    for (u32 i = 0; i < memory.memoryHeapCount; ++i) {
        const auto& heap = memory.memoryHeaps[i];
        if (heap.flags & vk::MemoryHeapFlagBits::eDeviceLocal) {
            ret += heap.size;
        }
    }
    return ret;
}

std::vector<GpuCard> readCards(vk::Instance instance, bool headless) {
    std::vector<GpuCard> ret;
    for (const auto device : instance.enumeratePhysicalDevices().value) {
        ret.push_back(readCard(device, instance, headless));
    }
    return ret;
}

std::vector<std::string> missing(const GpuCard& card) {
    if (card.props.apiVersion < vk::ApiVersion13) {
        return {fmt::format("Vulkan 1.3 (it has {})", versionText(card.props.apiVersion))};
    }
    std::vector<std::string> ret;
    auto features = card.features;
    for (const auto& need : FEATURES) {
        if (need.in(features) == vk::False) {
            ret.emplace_back(need.name);
        }
    }
    for (const auto& need : LIMITS) {
        if (const u32 has = need.of(card); has < need.min) {
            ret.push_back(fmt::format("{} of {} (it has {})", need.name, need.min, has));
        }
    }
    if (!(card.props11.subgroupSupportedOperations & vk::SubgroupFeatureFlagBits::eQuad) ||
        !(card.props11.subgroupSupportedStages & vk::ShaderStageFlagBits::eCompute)) {
        ret.emplace_back("subgroup quad operations in compute shaders");
    }
    for (const auto& need : FORMATS) {
        if ((card.formats.at(std::to_underlying(need.format)) & need.features) != need.features) {
            ret.emplace_back(need.text);
        }
    }
    if (!card.graphics_family) {
        ret.emplace_back("drawing in the window");
    }
    return ret;
}

GpuExtras extras(const GpuCard& card) {
    return {
        .memory_budget = card.has(vk::EXTMemoryBudgetExtensionName),
        .swapchain_maintenance = card.has(vk::EXTSwapchainMaintenance1ExtensionName),
        .device_fault = card.has(vk::EXTDeviceFaultExtensionName),
        .calibrated_timestamps = card.has(vk::EXTCalibratedTimestampsExtensionName),
        .buffer_marker = card.has(vk::AMDBufferMarkerExtensionName),
        .wide_lines = card.features.core.features.wideLines == vk::True,
        .float16 = card.features.v12.shaderFloat16 == vk::True,
    };
}

const GpuCard* bestCard(std::span<const GpuCard> cards, std::string_view name, bool software) {
    const auto named = [wanted = toLower(name)](const GpuCard& card) { return !wanted.empty() && toLower(card.name()).contains(wanted); };
    const auto score = [&](const GpuCard& card) { return std::tuple{named(card), rank(card.props.deviceType), card.videoMemory()}; };
    const GpuCard* ret = nullptr;
    for (const auto& card : cards) {
        const bool usable = missing(card).empty() && (software || named(card) || card.props.deviceType != vk::PhysicalDeviceType::eCpu);
        if (usable && (ret == nullptr || score(card) > score(*ret))) {
            ret = &card;
        }
    }
    return ret;
}

std::string whyNoCard(std::span<const GpuCard> cards) {
    constexpr usize MAX_THINGS = 3;  // The window with this text is as wide as its longest line.
    std::string ret;
    for (const auto& card : cards) {
        if (const auto lacks = missing(card); !lacks.empty()) {
            ret += fmt::format("{} does not support {}{}.\n", card.name(), fmt::join(lacks | std::views::take(MAX_THINGS), ", "),
                               lacks.size() > MAX_THINGS ? fmt::format(" and {} more things", lacks.size() - MAX_THINGS) : "");
        }
    }
    if (ret.empty()) {
        return fmt::format("No graphics card with Vulkan was found.\n{}", DRIVER_ADVICE);
    }
    return fmt::format("{}{} If that does not help, the card is too old for this game.", ret, DRIVER_ADVICE);
}

std::string describe(const GpuCard& card) {
    const auto& limits = card.props.limits;
    std::string ret = fmt::format("{}\n", card.name());
    // NOLINTNEXTLINE(cppcoreguidelines-missing-std-forward) It is there, but clang-tidy does not see it in a lambda.
    const auto line = [&ret]<typename... Args>(fmt::format_string<Args...> format, Args&&... args) {
        ret += "    ";
        fmt::format_to(std::back_inserter(ret), format, std::forward<Args>(args)...);
        ret += '\n';
    };

    const auto lacks = missing(card);
    line("Missing: {}", lacks.empty() ? "nothing" : fmt::format("{}", fmt::join(lacks, ", ")));
    line("Type: {}, vendor 0x{:04x}, device 0x{:04x}", vk::to_string(card.props.deviceType), card.props.vendorID, card.props.deviceID);
    line("Driver: {} {} (0x{:x})", std::string_view{card.props12.driverName}, std::string_view{card.props12.driverInfo}, card.props.driverVersion);
    line("Vulkan: {}", versionText(card.props.apiVersion));

    const auto can = extras(card);
    line("Extras: memory budget {}, swapchain maintenance {}, device fault {}, calibrated timestamps {}, buffer marker {}, wide lines {}, float16 {}",
         can.memory_budget, can.swapchain_maintenance, can.device_fault, can.calibrated_timestamps, can.buffer_marker, can.wide_lines, can.float16);

    for (u32 i = 0; i < card.memory.memoryHeapCount; ++i) {
        const auto& heap = card.memory.memoryHeaps[i];
        line("Memory {}: {} {}", i, bytesToString(heap.size), vk::to_string(heap.flags));
        for (u32 j = 0; j < card.memory.memoryTypeCount; ++j) {
            if (const auto& type = card.memory.memoryTypes[j]; type.heapIndex == i) {
                line("    Type {}: {}", j, vk::to_string(type.propertyFlags));
            }
        }
    }
    for (usize i = 0; i < card.families.size(); ++i) {
        const auto& family = card.families[i];
        const char* use = card.graphics_family == i ? ", for graphics" : (card.transfer_family == i ? ", for uploads" : "");
        line("Queues {}: {} x {}, {} timestamp bits{}", i, family.queueCount, vk::to_string(family.queueFlags), family.timestampValidBits, use);
    }

    for (const auto& need : LIMITS) {
        line("{}: {}", need.name, need.of(card));
    }
    line("maxPushConstantsSize: {}", limits.maxPushConstantsSize);
    line("maxUniformBufferRange: {}", limits.maxUniformBufferRange);
    line("maxStorageBufferRange: {}", limits.maxStorageBufferRange);
    line("maxImageArrayLayers: {}", limits.maxImageArrayLayers);
    line("maxSamplerAnisotropy: {}", limits.maxSamplerAnisotropy);
    line("maxMemoryAllocationCount: {}", limits.maxMemoryAllocationCount);
    line("maxComputeWorkGroupInvocations: {}", limits.maxComputeWorkGroupInvocations);
    line("maxComputeSharedMemorySize: {}", limits.maxComputeSharedMemorySize);
    line("minUniformBufferOffsetAlignment: {}", limits.minUniformBufferOffsetAlignment);
    line("timestampPeriod: {}", limits.timestampPeriod);

    for (usize i = 1; i < FMT_COUNT; ++i) {
        line("{}: {}", as<Fmt>(i), vk::to_string(card.formats.at(i)));
    }
    line("Extensions: {}", fmt::join(card.extensions, " "));
    return ret;
}

vk::ResultValue<vk::Device> createDevice(const GpuCard& card, const GpuExtras& extras, bool headless) {
    GpuFeatures features;
    for (const auto& need : FEATURES) {
        need.in(features) = vk::True;
    }
    features.core.features.wideLines = extras.wide_lines ? vk::True : vk::False;
    features.v12.shaderFloat16 = extras.float16 ? vk::True : vk::False;
    void* chain = &features.chain();

    std::vector<const char*> extensions;
    if (!headless) {
        extensions.push_back(vk::KHRSwapchainExtensionName);
    }
    if (extras.memory_budget) {
        extensions.push_back(vk::EXTMemoryBudgetExtensionName);
    }
    if (extras.calibrated_timestamps) {
        extensions.push_back(vk::EXTCalibratedTimestampsExtensionName);
    }
    if (extras.buffer_marker) {
        extensions.push_back(vk::AMDBufferMarkerExtensionName);
    }
    vk::PhysicalDeviceSwapchainMaintenance1FeaturesEXT swapchain{.pNext = chain, .swapchainMaintenance1 = vk::True};
    if (extras.swapchain_maintenance) {
        extensions.push_back(vk::EXTSwapchainMaintenance1ExtensionName);
        chain = &swapchain;
    }
    vk::PhysicalDeviceFaultFeaturesEXT fault{.pNext = chain, .deviceFault = vk::True};
    if (extras.device_fault) {
        extensions.push_back(vk::EXTDeviceFaultExtensionName);
        chain = &fault;
    }

    const f32 priority = 1.0F;
    std::vector<vk::DeviceQueueCreateInfo> queues;
    for (const auto family : {card.graphics_family, card.transfer_family}) {
        if (family) {
            queues.push_back({.queueFamilyIndex = *family, .queueCount = 1, .pQueuePriorities = &priority});
        }
    }
    return card.vk.createDevice({
        .pNext = chain,
        .queueCreateInfoCount = as<u32>(queues.size()),
        .pQueueCreateInfos = queues.data(),
        .enabledExtensionCount = as<u32>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    });
}
}  // namespace mle
