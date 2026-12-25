#include "Swapchain.h"

#include <algorithm>
#include <chrono>
#include <span>
#include <utility>

#include "Gpu.h"
#include "mle/core/CVar.h"
#include "mle/core/Logger.h"
#include "mle/core/Profiler.h"

namespace mle {
namespace {
// Not in Swapchain, because the console can only have one of each name.
CVar<VSync> vsync_setting_{"gfx.vsync",
                           VSync::ON,
                           "ON: as many pictures as the screen shows. OFF: drawing never waits, and the screen can show parts of two pictures. "
                           "LOW_LATENCY: the same with whole pictures, if the card can do it",
                           {.saved = true}};

/// The first format that the window takes. Shaders write linear colors, so it has to be sRGB.
Fmt formatFor(std::span<const vk::SurfaceFormatKHR> possible) {
    for (const auto format : {Fmt::BGRA8_SRGB, Fmt::RGBA8_SRGB}) {
        if (std::ranges::contains(possible, vk::SurfaceFormatKHR{fmtInfo(format).vk, vk::ColorSpaceKHR::eSrgbNonlinear})) {
            return format;
        }
    }
    return Fmt::UNDEFINED;
}

vk::PresentModeKHR modeFor(VSync vsync, std::span<const vk::PresentModeKHR> possible) {
    using enum vk::PresentModeKHR;
    if (vsync == VSync::OFF && std::ranges::contains(possible, eImmediate)) {
        return eImmediate;
    }
    return vsync != VSync::ON && std::ranges::contains(possible, eMailbox) ? eMailbox : eFifo;  // Every driver has the last one.
}
}  // namespace

Swapchain::Swapchain(vk::SurfaceKHR surface) :
    surface_(surface) {
    for (auto& semaphore : free_) {
        semaphore = unwrap(Gpu::i().device().createSemaphore({}));  // Also without a surface, because one may come later.
    }
}

Swapchain::~Swapchain() {
    setSurface({});
    for (const auto semaphore : free_) {
        Gpu::i().device().destroySemaphore(semaphore);
    }
}

void Swapchain::setSurface(vk::SurfaceKHR surface) {
    if (surface_) {
        constexpr std::chrono::nanoseconds PATIENCE = 1s;  // For a driver that forgets a fence
        auto& gpu = Gpu::i();
        (void)gpu.queue().locked([](vk::Queue queue) { return queue.waitIdle(); });
        old_.push_back(std::exchange(chain_, {}));
        for (const auto& chain : old_) {
            if (!chain.shown.empty()) {
                (void)gpu.device().waitForFences(chain.shown, vk::True, as<u64>(PATIENCE.count()));
            }
        }
        dropOld(true);
        gpu.instance().destroySurfaceKHR(surface_);
    }
    surface_ = surface;
    surface_lost_ = false;
    flow_.renew();
}

Result Swapchain::beginFrame(vec2u size) {
    auto& gpu = Gpu::i();
    MLE_TRY(gpu.beginFrame());
    dropOld(false);
    if (size.x == 0 || size.y == 0 || surface_lost_) {
        return Result::OK;
    }
    auto& picture = gpu.frame().picture_;
    if (!surface_) {
        if (!own_ || own_->extent() != size) {
            own_ = unwrap(gpu.create(ImageCI{.name = "Window", .format = Fmt::BGRA8_SRGB, .extent = size}));
        }
        picture = {.image = own_.get(), .after = Image::UPLOADED};
    } else {
        size_ = size;
        // The size that the main thread knows can be older than what the system says.
        const bool is_other_size = size != extent_ && ask().currentExtent != vk::Extent2D{extent_.x, extent_.y};
        if (is_other_size || vsync_setting_.get() != vsync_) {
            flow_.renew();
        }
        if (flow_.begin([this] { return build(); }, [this] { return acquire(); })) {
            picture = {.image = chain_.images[index_].get(), .after = vk::ImageLayout::ePresentSrcKHR};
        }
    }
    if (picture.image != nullptr) {
        picture.image->filled_ = false;
    }
    return gpu.lost() ? Result::DEVICE_LOST : Result::OK;
}

Expected<GpuPoint> Swapchain::endFrame() {
    auto& gpu = Gpu::i();
    const auto* picture = gpu.frame().picture().image;
    MLE_CHECK(picture == nullptr || picture->filled(), "a frame that has a picture of the window must show() something");
    if (picture == nullptr || picture == own_.get()) {
        return gpu.endFrame();
    }
    constexpr auto ALL_STAGES = vk::PipelineStageFlagBits2::eAllCommands;
    const vk::SemaphoreSubmitInfo free{.semaphore = free_.at(gpu.frame().index()), .stageMask = ALL_STAGES};
    const vk::SemaphoreSubmitInfo drawn{.semaphore = chain_.drawn[index_], .stageMask = ALL_STAGES};
    const auto point_r = gpu.endFrame({&free, 1}, {&drawn, 1});
    if (point_r) {
        flow_.end([this] { return present(); });
    }
    return point_r;
}

PictureAnswer Swapchain::build() {
    MLE_PERF_SCOPE("Swapchain.Build");
    auto& gpu = Gpu::i();
    const auto caps = surface_lost_ ? vk::SurfaceCapabilitiesKHR{} : ask();
    if (caps.currentExtent.width == 0 || caps.currentExtent.height == 0) {
        return PictureAnswer::NOT_NOW;
    }
    const auto format = formatFor(gpu.card().vk.getSurfaceFormatsKHR(surface_).value);
    // We only copy into them. Overlays of other programs draw.
    constexpr auto USE = vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eColorAttachment;
    if (format == Fmt::UNDEFINED || (caps.supportedUsageFlags & USE) != USE) {
        MLE_E_EVERY(10s, "The window takes no pictures with 8 bits per color in sRGB.");
        return PictureAnswer::NOT_NOW;
    }
    vsync_ = vsync_setting_.get();
    const u32 max_count = caps.maxImageCount > 0 ? caps.maxImageCount : max<u32>();
    const auto mode = modeFor(vsync_, gpu.card().vk.getSurfacePresentModesKHR(surface_).value);
    waits_for_screen_ = mode == vk::PresentModeKHR::eFifo;
    const auto chain_r = gpu.device().createSwapchainKHR({
        .surface = surface_,
        .minImageCount = std::min(std::max(caps.minImageCount, FRAMES_IN_FLIGHT + 1), max_count),
        .imageFormat = fmtInfo(format).vk,
        .imageColorSpace = vk::ColorSpaceKHR::eSrgbNonlinear,
        .imageExtent = caps.currentExtent,
        .imageArrayLayers = 1,
        .imageUsage = USE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque,
        .presentMode = mode,
        .clipped = vk::True,
        .oldSwapchain = chain_.vk,
    });
    if (chain_.vk) {  // The driver does not take it any more, also after an error.
        if (!gpu.extras().swapchain_maintenance) {
            // Nobody says when the screen has let go of the semaphores. After this it has.
            (void)gpu.queue().locked([](vk::Queue queue) { return queue.waitIdle(); });
        }
        old_.push_back(std::exchange(chain_, {}));
    }
    if (toAnswer(chain_r.result) != PictureAnswer::OK) {
        return PictureAnswer::NOT_NOW;
    }

    chain_.vk = chain_r.value;
    extent_ = {caps.currentExtent.width, caps.currentExtent.height};
    for (const auto image : unwrap(gpu.device().getSwapchainImagesKHR(chain_.vk))) {
        chain_.images.push_back(gpu.wrap({.name = "Window", .format = format, .extent = extent_}, image));
        chain_.drawn.push_back(unwrap(gpu.device().createSemaphore({})));
    }
    return PictureAnswer::OK;
}

PictureAnswer Swapchain::acquire() {
    MLE_PERF_SCOPE("Swapchain.Wait");
    constexpr std::chrono::nanoseconds PATIENCE = 100ms;  // Some systems never have a picture for a window that nobody can see.
    auto& gpu = Gpu::i();
    const auto index_r = gpu.device().acquireNextImageKHR(chain_.vk, as<u64>(PATIENCE.count()), free_.at(gpu.frame().index()));
    index_ = index_r.value;
    return toAnswer(index_r.result);
}

PictureAnswer Swapchain::present() {
    MLE_PERF_SCOPE("Swapchain.Present");
    auto& gpu = Gpu::i();
    const auto fence = gpu.extras().swapchain_maintenance ? takeFence() : vk::Fence{};
    const vk::SwapchainPresentFenceInfoEXT when_over{.swapchainCount = 1, .pFences = &fence};
    const vk::PresentInfoKHR info{
        .pNext = fence ? &when_over : nullptr,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &chain_.drawn[index_],
        .swapchainCount = 1,
        .pSwapchains = &chain_.vk,
        .pImageIndices = &index_,
    };
    const auto res = gpu.queue().locked([&](vk::Queue queue) { return queue.presentKHR(info); });
    using enum vk::Result;
    const bool is_under_way = res == eSuccess || res == eSuboptimalKHR || res == eErrorOutOfDateKHR || res == eErrorSurfaceLostKHR;
    if (fence && is_under_way) {
        chain_.shown.push_back(fence);
    } else {
        gpu.device().destroyFence(fence);  // After any other error nobody will ever tell that it is over.
    }
    return toAnswer(res);
}

PictureAnswer Swapchain::toAnswer(vk::Result res) {
    switch (res) {
        case vk::Result::eSuccess:
            return PictureAnswer::OK;
        case vk::Result::eSuboptimalKHR:
            return PictureAnswer::SUBOPTIMAL;
        case vk::Result::eTimeout:
        case vk::Result::eNotReady:
            return PictureAnswer::NOT_NOW;
        case vk::Result::eErrorOutOfDateKHR:
            return PictureAnswer::OUT_OF_DATE;
        case vk::Result::eErrorSurfaceLostKHR:
            surface_lost_ = true;
            return PictureAnswer::OUT_OF_DATE;
        default:
            if (Gpu::i().failed(res) != Result::DEVICE_LOST) {
                MLE_E_EVERY(10s, "The window has no new picture: {}", vk::to_string(res));
            }
            return PictureAnswer::OUT_OF_DATE;
    }
}

vk::SurfaceCapabilitiesKHR Swapchain::ask() {
    auto [res, ret] = Gpu::i().card().vk.getSurfaceCapabilitiesKHR(surface_);
    if (toAnswer(res) != PictureAnswer::OK) {
        ret.currentExtent = vk::Extent2D{};
    } else if (ret.currentExtent.width == max<u32>()) {  // The window becomes as large as its pictures.
        ret.currentExtent.width = std::clamp(size_.x, ret.minImageExtent.width, ret.maxImageExtent.width);
        ret.currentExtent.height = std::clamp(size_.y, ret.minImageExtent.height, ret.maxImageExtent.height);
    }
    return ret;
}

vk::Fence Swapchain::takeFence() {
    const auto device = Gpu::i().device();
    const auto over = std::ranges::find_if(chain_.shown, [&](vk::Fence fence) { return device.getFenceStatus(fence) == vk::Result::eSuccess; });
    if (over == chain_.shown.end()) {
        return unwrap(device.createFence({}));
    }
    const auto ret = *over;
    chain_.shown.erase(over);
    check(device.resetFences(ret));
    return ret;
}

void Swapchain::dropOld(bool everything) {
    // The card has finished all frames with these: Gpu::beginFrame() has waited for the one before the last, and the last one had new pictures.
    static_assert(FRAMES_IN_FLIGHT <= 2);
    const auto device = Gpu::i().device();
    std::erase_if(old_, [&](const Chain& chain) {
        const auto is_over = [&](vk::Fence fence) { return device.getFenceStatus(fence) == vk::Result::eSuccess; };
        if (!everything && !std::ranges::all_of(chain.shown, is_over)) {
            return false;
        }
        for (const auto fence : chain.shown) {
            device.destroyFence(fence);
        }
        for (const auto semaphore : chain.drawn) {
            device.destroySemaphore(semaphore);
        }
        device.destroySwapchainKHR(chain.vk);
        return true;
    });
}
}  // namespace mle
