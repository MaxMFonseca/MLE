#include <algorithm>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include "GpuTest.h"
#include "mle/core/Core.h"
#include "mle/gpu/Readback.h"

namespace {
std::optional<ServiceScope<Gpu>> gpu_;
std::vector<ValidationMessage> messages_;
std::function<vk::Result(const vk::SubmitInfo2&)> on_submit_;
PFN_vkQueueSubmit2 driver_submit_ = nullptr;

VKAPI_ATTR VkResult VKAPI_CALL submit(VkQueue queue, u32 count, const VkSubmitInfo2* infos, VkFence fence) {
    const auto res = on_submit_(*rAs<const vk::SubmitInfo2*>(infos));  // The engine never has more than one.
    return res == vk::Result::eSuccess ? driver_submit_(queue, count, infos, fence) : as<VkResult>(res);
}

void startGpu() {
    gpu_.emplace(Gpu::CI{.app = "GpuTests", .headless = true, .validation = Validation::REQUIRED});
    MLE_CHECK(gpu_->result(), "{}", Gpu::error());
}

void takeMessages() {
    if (Gpu::running()) {
        EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());  // They can make some too.
    }
    std::ranges::move(takeValidationMessages(), std::back_inserter(messages_));
}

void failForMessages() {
    takeMessages();
    for (const auto& message : messages_) {
        ADD_FAILURE() << "Message of the validation layer: " << message.id << "\n" << message.text;
    }
    messages_.clear();
}

class GpuEnvironment : public ::testing::Environment {
  public:
    GpuEnvironment(int argc, char** argv) :
        args_(argv, argv + argc) {
        args_.push_back(ring_size_.data());
    }

    void SetUp() override {
        core_ = std::make_unique<Core>(Core::CI{.argc = as<int>(args_.size()), .argv = args_.data(), .name = "GpuTests"});
        threads::setCurrent(ThreadRole::RENDER, "main");
        startGpu();
    }
    void TearDown() override {
        gpu_.reset();
        failForMessages();
        threads::setCurrent(ThreadRole::MAIN, "main");
        core_.reset();
    }

  private:
    std::string ring_size_ = "--gpu.upload_ring_mb=4";  // Small, so it is always full.
    std::vector<char*> args_;
    std::unique_ptr<Core> core_;
};

class Gate : public ::testing::EmptyTestEventListener {
    void OnTestEnd(const ::testing::TestInfo& /*info*/) override { failForMessages(); }
};
}  // namespace

void expectMessage(std::string_view id) {
    takeMessages();
    const auto expected = std::erase_if(messages_, [id](const ValidationMessage& message) { return message.id.contains(id); });
    EXPECT_GT(expected, 0U) << "No message " << id;
}

WithoutGpu::WithoutGpu() {
    gpu_.reset();
}
WithoutGpu::~WithoutGpu() {
    startGpu();
}

void runFrames() {
    (void)unwrap(Gpu::i().upload(BufferCI{.name = "Last"}, Bytes(1)));  // The memory of a large upload is gone when the next one begins.
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    for (u32 i = 0; i <= FRAMES_IN_FLIGHT; ++i) {
        runFrame([](GpuFrame&) {});
    }
}

void waitForSubmits() {
    auto& uploader = *Gpu::i().uploader_;
    std::unique_lock lock(uploader.mutex_);
    uploader.submitted_cv_.wait(lock, [&] { return uploader.submitted_ == uploader.added_; });
}

Brake::Brake() {
    const vk::SemaphoreTypeCreateInfo type{.semaphoreType = vk::SemaphoreType::eTimeline};
    semaphore_ = unwrap(Gpu::i().device().createSemaphore({.pNext = &type}));
}
Brake::~Brake() {
    release();
    Gpu::i().retire([device = Gpu::i().device(), semaphore = semaphore_] { device.destroySemaphore(semaphore); });
}
void Brake::release() {
    if (!released_) {
        check(Gpu::i().device().signalSemaphore({.semaphore = semaphore_, .value = 1}));
        released_ = true;
    }
}

OnSubmit::OnSubmit(std::function<vk::Result(const vk::SubmitInfo2&)> f) {
    on_submit_ = std::move(f);
    driver_submit_ = std::exchange(VULKAN_HPP_DEFAULT_DISPATCHER.vkQueueSubmit2, submit);
}
OnSubmit::~OnSubmit() {
    VULKAN_HPP_DEFAULT_DISPATCHER.vkQueueSubmit2 = driver_submit_;
}

std::span<const u8> testBytes(u64 seed, u64 size) {
    static const auto TABLE = [] {
        Bytes ret(usize{64} << 20U);
        u64 state = 1;
        for (usize i = 0; i < ret.size(); i += sizeof(state)) {
            state ^= state << 13U;
            state ^= state >> 7U;
            state ^= state << 17U;
            std::memcpy(ret.data() + i, &state, sizeof(state));
        }
        return ret;
    }();
    constexpr u64 PRIME = 7'368'787;
    return std::span{TABLE}.subspan(seed * PRIME % (TABLE.size() - size), size);
}

Bytes testPixels(u64 seed, const ImageCI& ci) {
    auto ret = toBytes(testBytes(seed, imageBytes(ci.format, ci.extent, ci.mips, ci.layers)));
    if (ci.format == Fmt::D32F) {
        for (usize i = 0; i < ret.size(); i += sizeof(f32)) {
            const f32 value = as<f32>(ret[i]) / 255.0F;
            std::memcpy(ret.data() + i, &value, sizeof(value));
        }
    }
    return ret;
}

bool same(std::span<const u8> a, std::span<const u8> b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) == 0;
}

void expectBytes(const Buffer& buffer, std::span<const u8> bytes) {
    EXPECT_TRUE(same(unwrap(readback(buffer)), bytes)) << buffer.name();
}

void expectPixels(const Image& image, std::span<const u8> pixels) {
    for (u32 mip = 0; mip < image.mips(); ++mip) {
        const u64 size = imageBytes(image.format(), image.extent(mip));
        for (u32 layer = 0; layer < image.layers(); ++layer) {
            EXPECT_TRUE(same(unwrap(readback(image, mip, layer)), pixels.first(size))) << image.name() << " mip " << mip << " layer " << layer;
            pixels = pixels.subspan(size);
        }
    }
    EXPECT_TRUE(pixels.empty());
}

void copy(vk::CommandBuffer cmd, vk::Buffer from, u64 from_offset, vk::Buffer to, u64 to_offset, u64 size) {
    const vk::BufferCopy2 region{.srcOffset = from_offset, .dstOffset = to_offset, .size = size};
    cmd.copyBuffer2({.srcBuffer = from, .dstBuffer = to, .regionCount = 1, .pRegions = &region});
}

void barrier(vk::CommandBuffer cmd) {
    const vk::MemoryBarrier2 all{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands | vk::PipelineStageFlagBits2::eHost,
        .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
    };
    cmd.pipelineBarrier2({.memoryBarrierCount = 1, .pMemoryBarriers = &all});
}

void clear(vk::CommandBuffer cmd, const Image& image) {
    const vk::ImageMemoryBarrier2 to_target{
        .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
        .oldLayout = vk::ImageLayout::eUndefined,
        .newLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image.vk(),
        .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
    };
    cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &to_target});
    const vk::RenderingAttachmentInfo color{
        .imageView = image.view({.mips = 1, .layers = 1}),
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    const vk::Extent2D extent{image.extent().x, image.extent().y};
    cmd.beginRendering({.renderArea = {.extent = extent}, .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &color});
    cmd.endRendering();
}

// Graphics drivers never free all of their memory, and a report about them helps nobody.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "detect_leaks=0";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    // gtest deletes both.
    ::testing::AddGlobalTestEnvironment(new GpuEnvironment(argc, argv));
    ::testing::UnitTest::GetInstance()->listeners().Append(new Gate());
    return RUN_ALL_TESTS();
}
