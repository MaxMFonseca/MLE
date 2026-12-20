// A Vulkan driver for tests: lavapipe, the software driver of Mesa, with three kinds of queues like a real graphics card.
// Lavapipe has only one. So these three take turns, and none of them may wait for work that another one gets later.

#include <dlfcn.h>
#include <vulkan/vk_icd.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <mutex>
#include <string_view>

namespace {
struct Family {
    VkQueueFlags flags;
    VkExtent3D granularity;
};
constexpr std::array<Family, 3> FAMILIES = {{
    {VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT, {1, 1, 1}},  // NOLINT(bugprone-signed-bitwise) The flags of a C library
    {VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT, {1, 1, 1}},
    {VK_QUEUE_TRANSFER_BIT, {16, 16, 8}},  // Many AMD cards can only copy parts of images like this.
}};

template <typename F>
F symbol(const char* name) {
    static void* const LAVAPIPE = dlopen(MLE_LAVAPIPE, RTLD_NOW | RTLD_LOCAL);
    return LAVAPIPE != nullptr ? reinterpret_cast<F>(dlsym(LAVAPIPE, name)) : nullptr;
}

// Only one instance and one device exist at a time.
VkInstance instance_ = nullptr;
VkQueue real_queue_ = nullptr;
std::mutex queue_mutex_;

struct Queue {
    VK_LOADER_DATA loader;  // The loader writes something into every queue it sees.
};
std::array<Queue, FAMILIES.size()> queues_;

PFN_vkVoidFunction realFunction(VkInstance instance, const char* name) {
    static const auto GET = symbol<PFN_vkGetInstanceProcAddr>("vk_icdGetInstanceProcAddr");
    return GET != nullptr ? GET(instance, name) : nullptr;
}
template <typename F>
F real(const char* name) {
    return reinterpret_cast<F>(realFunction(instance_, name));
}

VKAPI_ATTR VkResult VKAPI_CALL createInstance(const VkInstanceCreateInfo* info, const VkAllocationCallbacks* allocator, VkInstance* out) {
    const auto res = reinterpret_cast<PFN_vkCreateInstance>(realFunction(nullptr, "vkCreateInstance"))(info, allocator, out);
    instance_ = res == VK_SUCCESS ? *out : nullptr;
    return res;
}

VKAPI_ATTR void VKAPI_CALL getQueueFamilies(VkPhysicalDevice /*card*/, uint32_t* count, VkQueueFamilyProperties* out) {
    if (out == nullptr) {
        *count = FAMILIES.size();
        return;
    }
    *count = std::min<uint32_t>(*count, FAMILIES.size());
    for (uint32_t i = 0; i < *count; ++i) {
        const auto& family = FAMILIES.at(i);
        out[i] = {.queueFlags = family.flags, .queueCount = 1, .timestampValidBits = 64, .minImageTransferGranularity = family.granularity};
    }
}
VKAPI_ATTR void VKAPI_CALL getQueueFamilies2(VkPhysicalDevice card, uint32_t* count, VkQueueFamilyProperties2* out) {
    std::array<VkQueueFamilyProperties, FAMILIES.size()> families{};
    getQueueFamilies(card, count, out != nullptr ? families.data() : nullptr);
    for (uint32_t i = 0; out != nullptr && i < *count; ++i) {
        out[i].queueFamilyProperties = families.at(i);
    }
}

VKAPI_ATTR VkResult VKAPI_CALL createDevice(VkPhysicalDevice card, const VkDeviceCreateInfo* info, const VkAllocationCallbacks* allocator, VkDevice* out) {
    const float priority = 1;
    const VkDeviceQueueCreateInfo queue{
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .pNext = nullptr,
        .flags = 0,
        .queueFamilyIndex = 0,
        .queueCount = 1,
        .pQueuePriorities = &priority,
    };
    auto one_queue = *info;
    one_queue.queueCreateInfoCount = 1;
    one_queue.pQueueCreateInfos = &queue;
    const auto res = real<PFN_vkCreateDevice>("vkCreateDevice")(card, &one_queue, allocator, out);
    if (res == VK_SUCCESS) {
        real<PFN_vkGetDeviceQueue>("vkGetDeviceQueue")(*out, 0, 0, &real_queue_);
        for (auto& fake : queues_) {
            set_loader_magic_value(&fake);
        }
    }
    return res;
}

VKAPI_ATTR void VKAPI_CALL getQueue(VkDevice /*device*/, uint32_t family, uint32_t /*index*/, VkQueue* out) {
    *out = reinterpret_cast<VkQueue>(&queues_.at(family));
}
VKAPI_ATTR void VKAPI_CALL getQueue2(VkDevice device, const VkDeviceQueueInfo2* info, VkQueue* out) {
    getQueue(device, info->queueFamilyIndex, 0, out);
}

VKAPI_ATTR VkResult VKAPI_CALL createCommandPool(VkDevice device, const VkCommandPoolCreateInfo* info, const VkAllocationCallbacks* allocator,
                                                 VkCommandPool* out) {
    auto first_family = *info;
    first_family.queueFamilyIndex = 0;
    return real<PFN_vkCreateCommandPool>("vkCreateCommandPool")(device, &first_family, allocator, out);
}

VKAPI_ATTR VkResult VKAPI_CALL submit(VkQueue /*queue*/, uint32_t count, const VkSubmitInfo2* infos, VkFence fence) {
    const std::scoped_lock lock(queue_mutex_);
    return real<PFN_vkQueueSubmit2>("vkQueueSubmit2")(real_queue_, count, infos, fence);
}
VKAPI_ATTR VkResult VKAPI_CALL queueWaitIdle(VkQueue /*queue*/) {
    const std::scoped_lock lock(queue_mutex_);
    return real<PFN_vkQueueWaitIdle>("vkQueueWaitIdle")(real_queue_);
}

PFN_vkVoidFunction getDeviceFunction(VkDevice device, const char* name);

/// What this driver does in its own way, or null.
PFN_vkVoidFunction own(std::string_view name) {
    struct Own {
        std::string_view name;
        PFN_vkVoidFunction function;
    };
    static const std::array ALL = {
        Own{"vkCreateInstance", reinterpret_cast<PFN_vkVoidFunction>(createInstance)},
        Own{"vkGetInstanceProcAddr", reinterpret_cast<PFN_vkVoidFunction>(vk_icdGetInstanceProcAddr)},
        Own{"vkGetDeviceProcAddr", reinterpret_cast<PFN_vkVoidFunction>(getDeviceFunction)},
        Own{"vkGetPhysicalDeviceQueueFamilyProperties", reinterpret_cast<PFN_vkVoidFunction>(getQueueFamilies)},
        Own{"vkGetPhysicalDeviceQueueFamilyProperties2", reinterpret_cast<PFN_vkVoidFunction>(getQueueFamilies2)},
        Own{"vkGetPhysicalDeviceQueueFamilyProperties2KHR", reinterpret_cast<PFN_vkVoidFunction>(getQueueFamilies2)},
        Own{"vkCreateDevice", reinterpret_cast<PFN_vkVoidFunction>(createDevice)},
        Own{"vkGetDeviceQueue", reinterpret_cast<PFN_vkVoidFunction>(getQueue)},
        Own{"vkGetDeviceQueue2", reinterpret_cast<PFN_vkVoidFunction>(getQueue2)},
        Own{"vkCreateCommandPool", reinterpret_cast<PFN_vkVoidFunction>(createCommandPool)},
        Own{"vkQueueSubmit2", reinterpret_cast<PFN_vkVoidFunction>(submit)},
        Own{"vkQueueWaitIdle", reinterpret_cast<PFN_vkVoidFunction>(queueWaitIdle)},
    };
    const auto* const it = std::ranges::find(ALL, name, &Own::name);
    return it != ALL.end() ? it->function : nullptr;
}

PFN_vkVoidFunction getDeviceFunction(VkDevice device, const char* name) {
    const auto function = own(name);
    return function != nullptr ? function : real<PFN_vkGetDeviceProcAddr>("vkGetDeviceProcAddr")(device, name);
}
}  // namespace

extern "C" {
__attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char* name) {
    const auto function = own(name);
    return function != nullptr ? function : realFunction(instance, name);
}
__attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance instance, const char* name) {
    const auto function = symbol<PFN_vk_icdGetPhysicalDeviceProcAddr>("vk_icdGetPhysicalDeviceProcAddr")(instance, name);
    return function != nullptr && own(name) != nullptr ? own(name) : function;
}
__attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t* version) {
    const auto negotiate = symbol<PFN_vk_icdNegotiateLoaderICDInterfaceVersion>("vk_icdNegotiateLoaderICDInterfaceVersion");
    return negotiate != nullptr ? negotiate(version) : VK_ERROR_INCOMPATIBLE_DRIVER;
}
}
