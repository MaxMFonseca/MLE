#pragma once

#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "Vulkan.h"
#include "mle/utils/Utils.h"

struct SDL_SharedObject;

namespace mle {
/// Checks every Vulkan call, with the validation layer of the Vulkan SDK.
enum class Validation : u8 {
    OFF,
    AUTO,      ///< The setting gpu.validation decides: on in debug builds, when the layer is installed.
    REQUIRED,  ///< Without the layer nothing starts. For tests.
};

/// A complaint of the validation layer: a mistake in our code, never a problem of the player.
struct ValidationMessage {
    std::string id;  ///< Like VUID-vkCmdCopyBuffer-srcBuffer-00118 or SYNC-HAZARD-READ-AFTER-WRITE
    std::string text;
};
/// The first 20 of each kind since the last call, also those from starting and stopping. They are in the log too. Any thread.
[[nodiscard]] std::vector<ValidationMessage> takeValidationMessages();

/// The Vulkan library, loaded at run time, and our connection to it.
class VulkanInstance final {
  public:
    MLE_NO_COPY_MOVE(VulkanInstance)

    struct CreateInfo {
        std::string app;
        bool headless = false;
        bool validation = false;
        bool validation_required = false;
    };
    using CI = CreateInfo;

    /// The error is a text for the player.
    static std::expected<std::unique_ptr<VulkanInstance>, std::string> create(const CI& ci);
    ~VulkanInstance();

    [[nodiscard]] vk::Instance vk() const { return instance_; }
    /// Names and labels for debuggers can be set.
    [[nodiscard]] bool debugUtils() const { return debug_utils_; }
    /// The part of GpuExtras::swapchain_maintenance that belongs to the instance is there.
    [[nodiscard]] bool surfaceMaintenance() const { return surface_maintenance_; }

  private:
    VulkanInstance() = default;

    bool loadLibrary(bool headless);

  private:
    SDL_SharedObject* library_ = nullptr;
    vk::Instance instance_;
    vk::DebugUtilsMessengerEXT messenger_;
    bool debug_utils_ = false;
    bool surface_maintenance_ = false;
};
}  // namespace mle
