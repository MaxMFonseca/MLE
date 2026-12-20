#include "Gpu.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <iterator>
#include <string_view>

#include "mle/core/CrashHandler.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Paths.h"
#include "mle/core/Profiler.h"
#include "mle/core/Threads.h"
#include "mle/utils/File.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
/// Names of all buffers and images that exist.
std::string namesOfAll(VmaAllocator allocator) {
    constexpr std::string_view BEGIN = "\"Name\": \"";
    char* json = nullptr;
    vmaBuildStatsString(allocator, &json, VK_TRUE);
    std::string ret;
    for (std::string_view rest = json; rest.contains(BEGIN);) {
        rest.remove_prefix(rest.find(BEGIN) + BEGIN.size());
        ret += ret.empty() ? "" : ", ";
        ret += rest.substr(0, rest.find('"'));
    }
    vmaFreeStatsString(allocator, json);
    return ret;
}

bool hasPart(const Buffer& buffer, u64 offset, u64 size) {
    const bool ret = size > 0 && size <= buffer.size() && offset <= buffer.size() - size;
    if (!ret) {
        MLE_E("Buffer '{}' with {} bytes has no {} bytes at {}.", buffer.name(), buffer.size(), size, offset);
    }
    return ret;
}
}  // namespace

Result Gpu::init(const CI& ci) {
    error_ = start(ci);
    if (!error_.empty()) {
        MLE_E("{}", error_);
        shutdown();
        return Result::UNSUPPORTED;
    }
    return Result::OK;
}

std::string Gpu::start(const CI& ci) {
    auto vulkan_r = VulkanInstance::create({
        .app = ci.app,
        .headless = ci.headless,
        .validation = ci.validation == Validation::REQUIRED || (ci.validation == Validation::AUTO && validation_setting_.get()),
        .validation_required = ci.validation == Validation::REQUIRED,
    });
    if (!vulkan_r) {
        return std::move(vulkan_r).error();
    }
    vulkan_ = std::move(*vulkan_r);

    cards_ = readCards(vulkan_->vk(), ci.headless);
    const auto wanted = ci.device.empty() ? device_setting_.get() : ci.device;
    const auto* best = bestCard(cards_, wanted, ci.headless || software_setting_.get());
    if (best == nullptr) {
        return whyNoCard(cards_) + writeReport();
    }
    for (const auto& card : cards_) {
        if (const auto lacks = missing(card); !lacks.empty()) {
            MLE_W("{} is not used, because it does not support {}.", card.name(), fmt::join(lacks, ", "));
        }
    }
    if (!toLower(best->name()).contains(toLower(wanted))) {
        MLE_W("The engine does not run on a graphics card with '{}' in its name.", wanted);
    }
    card_ = *best;
    extras_ = mle::extras(card_);
    extras_.swapchain_maintenance = extras_.swapchain_maintenance && vulkan_->surfaceMaintenance();

    const auto device_r = createDevice(card_, extras_, ci.headless);
    if (device_r.result != vk::Result::eSuccess) {
        return fmt::format("{} does not start ({}).\nPlease install the newest driver for it.{}", card_.name(), vk::to_string(device_r.result), writeReport());
    }
    device_ = device_r.value;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(device_);

    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo allocator{};
    allocator.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT | (extras_.memory_budget ? VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT : 0U);
    allocator.physicalDevice = card_.vk;
    allocator.device = device_;
    allocator.pVulkanFunctions = &functions;
    allocator.instance = vulkan_->vk();
    allocator.vulkanApiVersion = vk::ApiVersion13;
    check(vk::Result{vmaCreateAllocator(&allocator, &allocator_)});

    for (const auto& [id, family] : {std::pair{QueueId::GRAPHICS, card_.graphics_family}, std::pair{QueueId::TRANSFER, card_.transfer_family}}) {
        if (family) {
            families_.push_back(*family);
            queues_.at(std::to_underlying(id)) = std::make_unique<GpuQueue>(device_, id, *family);
        }
    }
    auto ring_r = Buffer::create({.name = "Upload ring", .size = u64{ring_setting_.get()} << 20U}, Buffer::Kind::STAGING);
    if (!ring_r) {
        return "There is not enough free memory. Please close other programs.";
    }
    uploader_ = std::make_unique<Uploader>(std::move(*ring_r));
    heap_ = std::make_unique<Heap>();

    const auto text = fmt::format("{}, driver {} {}, {} of memory", card_.name(), std::string_view{card_.props12.driverName},
                                  std::string_view{card_.props12.driverInfo}, bytesToString(card_.videoMemory()));
    MLE_I("Graphics card: {}{}", text, card_.transfer_family ? ", with a queue for uploads" : "");
    if (card_.props.deviceType == vk::PhysicalDeviceType::eCpu) {
        MLE_W("The processor does the work of the graphics card, which is very slow.");
    }
    CrashHandler::i().setInfo("Graphics card", text);
    return {};
}

void Gpu::shutdown() {
    uploader_.reset();
    if (device_) {
        (void)device_.waitIdle();  // It only fails when the card is lost, and then nothing runs either.
        for (auto& frame : frames_) {
            frame.memory_.reset();
        }
        collect(true);  // Images give their numbers back.
        heap_.reset();
        collect(true);
        const auto names = namesOfAll(allocator_);
        MLE_ASSERT(names.empty(), "still there when the graphics card is stopped: {}", names);
        if (!names.empty()) {
            // They need the device. The system takes everything back anyway, and a player should not see a crash at the end of the game.
            MLE_E("Still there when the graphics card is stopped: {}", names);
            [[maybe_unused]] const auto* stays = vulkan_.release();
            return;
        }
        vmaDestroyAllocator(allocator_);
        for (auto& queue : queues_) {
            queue.reset();
        }
        device_.destroy();
    }
    vulkan_.reset();
}

std::string Gpu::writeReport() const {
    std::string text = fmt::format("{} {}, {} build\n", ENGINE_NAME, ENGINE_VERSION, IS_DEBUG_BUILD ? "debug" : "release");
    if (allocator_ != nullptr) {
        const auto mem = memory();
        text += fmt::format("Runs on {}\n{} in buffers and images. The program uses {} of the memory of the card, and can have {}.\n", card_.name(),
                            bytesToString(mem.used), bytesToString(mem.on_card), bytesToString(mem.available));
    }
    for (const auto& card : cards_) {
        text += "\n" + describe(card);
    }
    const auto path = Paths::i().user() / "gpu_report.txt";
    if (isError(writeFileAtomic(path, text))) {
        return {};
    }
    MLE_I("Report about the graphics cards: {}", path);
    return fmt::format("\nDetails are in {}", path);
}

Expected<BufferHnd> Gpu::create(const BufferCI& ci) {
    return Buffer::create(ci, ci.readback ? Buffer::Kind::READBACK : Buffer::Kind::GPU);
}

Expected<ImageHnd> Gpu::create(const ImageCI& ci) {
    return Image::create(ci);
}

ImageHnd Gpu::wrap(const ImageCI& ci, vk::Image image) const {
    ImageHnd ret{new Image(ci)};  // The constructor is private
    ret->image_ = image;
    setName(image, ci.name);
    return ret;
}

Expected<BufferHnd> Gpu::upload(BufferCI ci, Bytes data) {
    ci.size = ci.size == 0 ? data.size() : ci.size;
    if (data.empty() || data.size() > ci.size) {
        MLE_E("Buffer '{}' with {} bytes cannot be filled with {} bytes.", ci.name, ci.size, data.size());
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    auto buffer_r = create(ci);
    if (buffer_r) {
        uploader_->addNew(**buffer_r, std::move(data));
    }
    return buffer_r;
}

Expected<ImageHnd> Gpu::upload(const ImageCI& ci, Bytes data) {
    auto image_r = create(ci);
    if (!image_r) {
        return image_r;
    }
    if (const u64 bytes = imageBytes(ci.format, ci.extent, ci.mips, ci.layers); data.size() != bytes) {
        MLE_E("Image '{}' with {}x{} pixels {}, {} mips and {} layers needs {} bytes, not {}.", ci.name, ci.extent.x, ci.extent.y, ci.format, ci.mips,
              ci.layers, bytes, data.size());
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    constexpr u64 GAPS = 4096;  // Between the mips
    if (const u64 max_size = card_.props13.maxBufferSize - GAPS; data.size() > max_size) {
        MLE_E("Image '{}' has {} bytes, but this card takes only {} at once.", ci.name, data.size(), max_size);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    uploader_->addNew(**image_r, std::move(data));
    return image_r;
}

Expected<UploadId> Gpu::upload(Buffer& to, u64 offset, Bytes data) {
    if (!hasPart(to, offset, data.size())) {
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    return uploader_->add(to, offset, std::move(data));
}

Expected<UploadId> Gpu::uploadUnused(Buffer& to, u64 offset, Bytes data) {
    if (!hasPart(to, offset, data.size())) {
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    return uploader_->addUnused(to, offset, std::move(data));
}

Expected<UploadId> Gpu::upload(Image& to, const ImagePart& part, Bytes data) {
    const u32 block = fmtInfo(to.format()).block_size;
    const auto fits = [block](u32 offset, u32 size, u32 all) {
        const bool inside = size > 0 && size <= all && offset <= all - size;
        return inside && offset % block == 0 && (size % block == 0 || offset + size == all);
    };
    const vec2u all = part.mip < to.mips() && part.layer < to.layers() ? to.extent(part.mip) : vec2u{};
    if (!fits(part.offset.x, part.extent.x, all.x) || !fits(part.offset.y, part.extent.y, all.y)) {
        MLE_E("Image '{}' with {}x{} pixels {}, {} mips and {} layers has no part of {}x{} at {}, {} in mip {} of layer {}.", to.name(), to.extent().x,
              to.extent().y, to.format(), to.mips(), to.layers(), part.extent.x, part.extent.y, part.offset.x, part.offset.y, part.mip, part.layer);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    if (const u64 bytes = imageBytes(to.format(), part.extent); data.size() != bytes) {
        MLE_E("A part of {}x{} pixels of image '{}' needs {} bytes, not {}.", part.extent.x, part.extent.y, to.name(), bytes, data.size());
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    return uploader_->add(to, part, std::move(data));
}

Expected<GpuPoint> Gpu::waitUploads(std::chrono::nanoseconds timeout) {
    return uploader_->wait(timeout);
}

Result Gpu::beginFrame(std::chrono::nanoseconds timeout) {
    MLE_ASSERT_THREAD(RENDER);
    MLE_ASSERT(!frame_open_, "endFrame() is missing");
    const u64 number = frame_number_;
    auto& frame = frames_.at(number % FRAMES_IN_FLIGHT);
    {
        MLE_PERF_SCOPE("Gpu.Wait");
        MLE_TRY(wait(frame.point_, timeout));
    }
    if (lost()) {
        return Result::DEVICE_LOST;
    }
    frames_done_ = frame.number_;
    uploads_ = uploader_->makeReady();
    collect(false);

    frame.number_ = number;
    frame.cmd_ = queue().begin("Frame");
    frame.picture_ = {};
    frame.used_ = 0;
    frame_open_ = true;
    Jobs::i().runLane(JobLane::RENDER);
    return Result::OK;
}

GpuFrame& Gpu::frame() {
    MLE_ASSERT_THREAD(RENDER);
    MLE_ASSERT(frame_open_, "beginFrame() is missing");
    return frames_.at(frame_number_ % FRAMES_IN_FLIGHT);
}

Expected<GpuPoint> Gpu::endFrame(std::span<const vk::SemaphoreSubmitInfo> wait, std::span<const vk::SemaphoreSubmitInfo> signal) {
    auto& open = frame();
    // Before the submit: from now on other threads can submit work that is not over when this frame is.
    ++frame_number_;
    frame_open_ = false;
    const auto point_r = queue().submit({.cmds = {&open.cmd_, 1}, .after = {&uploads_, 1}, .wait = wait, .signal = signal});
    open.point_ = point_r.value_or(GpuPoint{});
    if (point_r) {
        frame_submitted_ = open.number_;
    }
    return point_r;
}

void Gpu::retire(std::move_only_function<void()> destroy, UploadId upload) {
    std::scoped_lock lock(retired_mutex_);
    retired_.push_back({.destroy = std::move(destroy), .frame = frame_number_, .upload = upload});
}

void Gpu::collect(bool everything) {
    const auto in_use = [&](const Retired& r) { return !everything && (r.frame > frames_done_ || !ready(r.upload)); };
    do {
        dead_.clear();
        {
            std::scoped_lock lock(retired_mutex_);
            const auto dead = std::ranges::stable_partition(retired_, in_use);
            std::ranges::move(dead, std::back_inserter(dead_));
            retired_.erase(dead.begin(), dead.end());
        }
        // Without the lock, because they may retire more.
        for (auto& r : dead_) {
            r.destroy();
        }
    } while (!dead_.empty());
}

Gpu::Memory Gpu::memory() const {
    vmaSetCurrentFrameIndex(allocator_, as<u32>(frame_number_));  // Only this asks the driver again.
    std::array<VmaBudget, VK_MAX_MEMORY_HEAPS> heaps{};
    vmaGetHeapBudgets(allocator_, heaps.data());
    Memory ret;
    for (u32 i = 0; i < card_.memory.memoryHeapCount; ++i) {
        ret.used += heaps.at(i).statistics.allocationBytes;
        if (card_.memory.memoryHeaps[i].flags & vk::MemoryHeapFlagBits::eDeviceLocal) {
            ret.on_card += heaps.at(i).usage;
            const auto& [blocks, allocations, block_bytes, allocation_bytes] = heaps.at(i).statistics;
            ret.reserve += block_bytes - std::min(allocation_bytes, block_bytes);  // Other threads may change them in between.
            ret.available += heaps.at(i).budget;
        }
    }
    return ret;
}

void Gpu::setName(vk::ObjectType type, u64 handle, const std::string& name) const {
    if (debugUtils()) {
        check(device_.setDebugUtilsObjectNameEXT({.objectType = type, .objectHandle = handle, .pObjectName = name.c_str()}));
    }
}

Result Gpu::failed(vk::Result res) {
    return res == vk::Result::eErrorDeviceLost ? lose(res) : toResult(res);
}

Result Gpu::lose(vk::Result why) {
    if (!lost_.exchange(true)) {
        MLE_E("The graphics card has stopped working. {}", why == vk::Result::eErrorDeviceLost ? faultReport() : vk::to_string(why));
    }
    return Result::DEVICE_LOST;
}

std::string Gpu::faultReport() const {
    if (!extras_.device_fault) {
        return "This driver cannot tell why.";
    }
    vk::DeviceFaultCountsEXT counts;
    (void)device_.getFaultInfoEXT(&counts, nullptr);
    std::vector<vk::DeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
    std::vector<vk::DeviceFaultVendorInfoEXT> details(counts.vendorInfoCount);
    counts.vendorBinarySize = 0;
    vk::DeviceFaultInfoEXT info{.pAddressInfos = addresses.data(), .pVendorInfos = details.data()};
    (void)device_.getFaultInfoEXT(&counts, &info);

    std::string ret{std::string_view{info.description}};
    for (const auto& address : addresses) {
        ret += fmt::format("\n    {} at 0x{:x}", vk::to_string(address.addressType), address.reportedAddress);
    }
    for (const auto& detail : details) {
        ret += fmt::format("\n    {}: 0x{:x}, 0x{:x}", std::string_view{detail.description}, detail.vendorFaultCode, detail.vendorFaultData);
    }
    return ret;
}
}  // namespace mle
