#pragma once

#include <algorithm>
#include <atomic>
#include <functional>
#include <map>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/gpu/Gpu.h"

/// Between the engine and the driver. It gives answers that the software driver never has, needs a while to let go of old pictures, and complains
/// about what neither that driver nor the validation layer notices. Tests can also read the pictures of a window.
class Driver final {
  public:
    MLE_NO_COPY_MOVE(Driver)
    Driver() {
        self_ = this;
        auto& calls = VULKAN_HPP_DEFAULT_DISPATCHER;
        calls.vkGetPhysicalDeviceSurfaceCapabilitiesKHR = [](VkPhysicalDevice card, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* ret) {
            if (std::ranges::contains(self_->lost_, surface)) {
                return VK_ERROR_SURFACE_LOST_KHR;
            }
            const auto res = self_->real_.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(card, surface, ret);
            if (self_->on_ask && self_->on_ask() != vk::Result::eSuccess) {
                ret->currentExtent = {0, 0};  // Windows does this when the window is minimised.
            }
            return res;
        };
        calls.vkDestroySurfaceKHR = [](VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks* memory) {
            std::erase(self_->lost_, surface);
            self_->real_.vkDestroySurfaceKHR(instance, surface, memory);
        };
        calls.vkCreateSwapchainKHR = [](VkDevice device, const VkSwapchainCreateInfoKHR* info, const VkAllocationCallbacks* memory, VkSwapchainKHR* ret) {
            for (auto& chain : self_->chains_) {
                EXPECT_TRUE(chain.is_old || chain.surface != info->surface || chain.vk == info->oldSwapchain) << "The window is in use.";
                chain.is_old |= chain.vk == info->oldSwapchain;
            }
            auto more = *info;
            more.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            const auto res = self_->real_.vkCreateSwapchainKHR(device, &more, memory, ret);
            self_->chains_.push_back({.vk = *ret, .surface = info->surface});
            self_->modes.push_back(as<vk::PresentModeKHR>(info->presentMode));
            return res;
        };
        calls.vkDestroySwapchainKHR = [](VkDevice device, VkSwapchainKHR vk, const VkAllocationCallbacks* memory) {
            std::erase_if(self_->chains_, [vk](const Chain& chain) {
                EXPECT_TRUE(chain.vk != vk || (!chain.is_shown && chain.fences.empty())) << "The screen still needs these pictures.";
                return chain.vk == vk;
            });
            self_->real_.vkDestroySwapchainKHR(device, vk, memory);
        };
        calls.vkAcquireNextImageKHR = [](VkDevice device, VkSwapchainKHR vk, u64 timeout, VkSemaphore semaphore, VkFence fence, u32* index) {
            const auto answer = self_->on_acquire ? self_->on_acquire() : vk::Result::eSuccess;
            if (answer != vk::Result::eSuccess && answer != vk::Result::eSuboptimalKHR) {
                return self_->say(answer, vk);
            }
            const auto res = self_->real_.vkAcquireNextImageKHR(device, vk, timeout, semaphore, fence, index);
            if (res != VK_SUCCESS) {
                return res;
            }
            const u64 frame = Gpu::i().frame_number_;
            const u64 last = std::exchange(self_->semaphores_[semaphore], frame);
            EXPECT_TRUE(last == 0 || last + FRAMES_IN_FLIGHT <= frame) << "The card may still wait for it.";
            return as<VkResult>(answer);
        };
        calls.vkQueuePresentKHR = [](VkQueue queue, const VkPresentInfoKHR* info) {
            const auto answer = self_->on_present ? self_->on_present() : vk::Result::eSuccess;
            if (answer == vk::Result::eErrorOutOfHostMemory || answer == vk::Result::eErrorDeviceLost) {
                return self_->say(answer, *info->pSwapchains);  // Nothing has happened. After the others the picture was shown all the same.
            }
            const auto chain = std::ranges::find(self_->chains_, *info->pSwapchains, &Chain::vk);
            if (const auto* fence = static_cast<const VkSwapchainPresentFenceInfoEXT*>(info->pNext); fence != nullptr) {
                chain->fences.push_back({.vk = *fence->pFences, .frame = Gpu::i().frame_number_});
            } else {
                chain->is_shown = true;
            }
            const auto res = self_->real_.vkQueuePresentKHR(queue, info);
            ++self_->shown;
            return res == VK_SUCCESS ? self_->say(answer, *info->pSwapchains) : res;
        };
        calls.vkDestroySemaphore = [](VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* memory) {
            self_->semaphores_.erase(semaphore);
            self_->real_.vkDestroySemaphore(device, semaphore, memory);
        };
        calls.vkQueueWaitIdle = [](VkQueue queue) {
            std::ranges::for_each(self_->chains_, [](Chain& chain) { chain.is_shown = false; });
            return self_->real_.vkQueueWaitIdle(queue);
        };
        calls.vkGetFenceStatus = [](VkDevice device, VkFence vk) {
            return self_->isStillNeeded(vk) ? VK_NOT_READY : self_->real_.vkGetFenceStatus(device, vk);
        };
        calls.vkWaitForFences = [](VkDevice device, u32 count, const VkFence* fences, VkBool32 all, u64 timeout) {
            for (auto& chain : self_->chains_) {
                std::erase_if(chain.fences, [&](const Fence& fence) { return std::ranges::contains(fences, fences + count, fence.vk); });
            }
            return self_->real_.vkWaitForFences(device, count, fences, all, timeout);
        };
    }
    ~Driver() { VULKAN_HPP_DEFAULT_DISPATCHER = real_; }

    // What to say instead of eSuccess
    std::function<vk::Result()> on_ask;
    std::function<vk::Result()> on_acquire;
    std::function<vk::Result()> on_present;

    std::vector<vk::PresentModeKHR> modes;  // Of all pictures that were made
    std::atomic<u32> shown = 0;

  private:
    struct Fence {
        VkFence vk = nullptr;
        u64 frame = 0;
    };
    struct Chain {
        VkSwapchainKHR vk = nullptr;
        VkSurfaceKHR surface = nullptr;
        bool is_old = false;
        bool is_shown = false;        // Without a fence, and the queue was not idle since
        std::vector<Fence> fences{};  // Nobody has seen yet that these are over.
    };

    VkResult say(vk::Result answer, VkSwapchainKHR vk) {
        if (answer == vk::Result::eErrorSurfaceLostKHR) {
            lost_.push_back(std::ranges::find(chains_, vk, &Chain::vk)->surface);
        }
        return as<VkResult>(answer);
    }
    /// The screen needs a picture for some frames.
    bool isStillNeeded(VkFence vk) {
        constexpr u64 FRAMES = 3;
        for (auto& chain : chains_) {
            if (const auto fence = std::ranges::find(chain.fences, vk, &Fence::vk); fence != chain.fences.end()) {
                if (Gpu::i().frame_number_ < fence->frame + FRAMES || real_.vkGetFenceStatus(Gpu::i().device(), vk) != VK_SUCCESS) {
                    return true;
                }
                chain.fences.erase(fence);
            }
        }
        return false;
    }

    vk::detail::DispatchLoaderDynamic real_ = VULKAN_HPP_DEFAULT_DISPATCHER;
    std::vector<Chain> chains_;
    std::vector<VkSurfaceKHR> lost_;
    std::map<VkSemaphore, u64> semaphores_;  // In which frame each one was used last
    static inline Driver* self_ = nullptr;
};
