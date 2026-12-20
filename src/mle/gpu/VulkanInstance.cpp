#include "VulkanInstance.h"

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_loadso.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <mutex>
#include <span>

#include "mle/core/Logger.h"
#include "mle/window/Window.h"

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace mle {
namespace {
constexpr auto VALIDATION_LAYER = "VK_LAYER_KHRONOS_validation";
#ifdef _WIN32
constexpr auto LIBRARY = "vulkan-1.dll";
#else
constexpr auto LIBRARY = "libvulkan.so.1";
#endif

std::mutex messages_mutex_;
std::vector<ValidationMessage> messages_;

VKAPI_ATTR vk::Bool32 VKAPI_CALL onMessage(vk::DebugUtilsMessageSeverityFlagBitsEXT severity, vk::DebugUtilsMessageTypeFlagsEXT /*types*/,
                                           const vk::DebugUtilsMessengerCallbackDataEXT* data, void* /*user*/) {
    constexpr isize MAX_OF_A_KIND = 20;  // The same mistake can come back every frame.
    const std::string_view id = data->pMessageIdName != nullptr ? data->pMessageIdName : "";
    if (id == "Undefined-Value-ShaderOutputNotConsumed-DynamicRendering") {
        return vk::False;  // A shader with more colors than a pass has is no mistake: mle/surface.glsl is used for several kinds of passes.
    }
    std::scoped_lock lock(messages_mutex_);
    if (std::ranges::count(messages_, id, &ValidationMessage::id) < MAX_OF_A_KIND) {
        messages_.emplace_back(std::string{id}, data->pMessage);
        if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eError) {
            MLE_E("{}", data->pMessage);
        } else {
            MLE_W("{}", data->pMessage);
        }
    }
    return vk::False;
}

bool have(std::span<const vk::ExtensionProperties> extensions, std::string_view name) {
    return std::ranges::any_of(extensions, [name](const auto& e) { return std::string_view{e.extensionName} == name; });
}
}  // namespace

std::vector<ValidationMessage> takeValidationMessages() {
    std::scoped_lock lock(messages_mutex_);
    return std::exchange(messages_, {});
}

bool VulkanInstance::loadLibrary(bool headless) {
    SDL_FunctionPointer get = nullptr;
    if (headless) {
        const char* path = SDL_GetHint(SDL_HINT_VULKAN_LIBRARY);
        library_ = SDL_LoadObject(path != nullptr ? path : LIBRARY);
        get = library_ != nullptr ? SDL_LoadFunction(library_, "vkGetInstanceProcAddr") : nullptr;
    } else {
        get = SDL_Vulkan_GetVkGetInstanceProcAddr();  // SDL has loaded it for the window.
    }
    if (get == nullptr) {
        MLE_E("No Vulkan library: {}", SDL_GetError());
        return false;
    }
    VULKAN_HPP_DEFAULT_DISPATCHER.init(rAs<PFN_vkGetInstanceProcAddr>(get));
    return true;
}

std::expected<std::unique_ptr<VulkanInstance>, std::string> VulkanInstance::create(const CI& ci) {
    std::unique_ptr<VulkanInstance> ret{new VulkanInstance()};  // The constructor is private
    if (!ret->loadLibrary(ci.headless)) {
        return std::unexpected(fmt::format("Vulkan was not found on this computer.\n{}", DRIVER_ADVICE));
    }

    std::vector<const char*> layers;
    auto available = unwrap(vk::enumerateInstanceExtensionProperties());
    if (ci.validation) {
        const auto installed = unwrap(vk::enumerateInstanceLayerProperties());
        const auto layer = std::ranges::find(installed, VALIDATION_LAYER, [](const auto& l) { return std::string_view{l.layerName}; });
        if (layer != installed.end()) {
            layers.push_back(VALIDATION_LAYER);
            const auto more = unwrap(vk::enumerateInstanceExtensionProperties(std::string{VALIDATION_LAYER}));
            available.insert(available.end(), more.begin(), more.end());
            MLE_I("Validation layer {} checks every Vulkan call.", versionText(layer->specVersion));
        } else if (ci.validation_required) {
            return std::unexpected("The Vulkan validation layer is not installed. It comes with the Vulkan SDK. VK_LAYER_PATH can point to its folder.");
        } else {
            MLE_I("The Vulkan validation layer is not installed. Mistakes in Vulkan calls stay unnoticed.");
        }
    }

    std::vector<const char*> extensions;
    const auto enable = [&](const char* name) {
        const bool has = have(available, name);
        if (has) {
            extensions.push_back(name);
        }
        return has;
    };
    ret->debug_utils_ = enable(vk::EXTDebugUtilsExtensionName);
    if (!ci.headless) {
        std::ranges::copy(Window::getRequiredInstanceExtensions(), std::back_inserter(extensions));
        ret->surface_maintenance_ = enable(vk::KHRGetSurfaceCapabilities2ExtensionName) && enable(vk::EXTSurfaceMaintenance1ExtensionName);
    }

    // Synchronisation is where most mistakes happen, and the layer checks it only when asked to. By default it also stops after
    // ten messages of a kind, and a later test would not see its own. What shaders reach through addresses or arrays of images it never sees.
    enable(vk::EXTLayerSettingsExtensionName);
    constexpr vk::Bool32 ON = vk::True;
    constexpr vk::Bool32 NO = vk::False;
    const std::array settings = {
        vk::LayerSettingEXT{VALIDATION_LAYER, "validate_sync", vk::LayerSettingTypeEXT::eBool32, 1, &ON},
        vk::LayerSettingEXT{VALIDATION_LAYER, "syncval_shader_accesses_heuristic", vk::LayerSettingTypeEXT::eBool32, 1, &ON},
        vk::LayerSettingEXT{VALIDATION_LAYER, "enable_message_limit", vk::LayerSettingTypeEXT::eBool32, 1, &NO},
    };
    vk::LayerSettingsCreateInfoEXT layer_settings{.settingCount = as<u32>(settings.size()), .pSettings = settings.data()};
    // As a part of the instance it also sees what goes wrong while the instance starts and stops.
    const vk::DebugUtilsMessengerCreateInfoEXT messenger{
        .pNext = &layer_settings,
        .messageSeverity = vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning | vk::DebugUtilsMessageSeverityFlagBitsEXT::eError,
        .messageType = vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation,
        .pfnUserCallback = onMessage,
    };

    const vk::ApplicationInfo app{
        .pApplicationName = ci.app.c_str(),
        .pEngineName = ENGINE_NAME,
        .apiVersion = vk::ApiVersion13,
    };
    const auto instance_r = vk::createInstance({
        .pNext = layers.empty() ? nullptr : &messenger,
        .pApplicationInfo = &app,
        .enabledLayerCount = as<u32>(layers.size()),
        .ppEnabledLayerNames = layers.data(),
        .enabledExtensionCount = as<u32>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    });
    if (instance_r.result != vk::Result::eSuccess) {
        return std::unexpected(fmt::format("Vulkan does not start ({}).\n{}", vk::to_string(instance_r.result), DRIVER_ADVICE));
    }
    ret->instance_ = instance_r.value;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(ret->instance_);
    if (!layers.empty()) {
        auto info = messenger;
        info.pNext = nullptr;
        ret->messenger_ = unwrap(ret->instance_.createDebugUtilsMessengerEXT(info));
    }
    return ret;
}

VulkanInstance::~VulkanInstance() {
    if (messenger_) {
        instance_.destroyDebugUtilsMessengerEXT(messenger_);
    }
    if (instance_) {
        instance_.destroy();
    }
    SDL_UnloadObject(library_);
}
}  // namespace mle
