#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <glm/gtc/packing.hpp>
#include <iterator>
#include <memory>
#include <optional>
#include <vector>

#ifdef __linux__
#include <dlfcn.h>
#endif

#include "GpuTest.h"
#include "World.h"
#include "mle/assets/Assets.h"
#include "mle/core/Core.h"
#include "mle/core/Paths.h"
#include "mle/utils/File.h"

namespace {
std::optional<ServiceScope<Gpu>> gpu_;
std::optional<ServiceScope<Pipelines>> pipelines_;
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
    pipelines_.emplace();
}
void stopGpu() {
    pipelines_.reset();
    gpu_.reset();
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
        args_.push_back(check_.data());
    }

    void SetUp() override {
        // Two mods of the player, for tests that write files.
        std::vector<Files::Layer> mods;
        for (const std::string mod : {"ann", "bob"}) {
            const auto dir = testDir() / "mod" / mod;
            std::filesystem::create_directories(dir);
            mods.push_back({.name = "mods/" + mod, .path = dir, .watched = true});
        }
        core_ = std::make_unique<Core>(Core::CI{
            .argc = as<int>(args_.size()),
            .argv = args_.data(),
            .name = "GpuTests",
            .layers = std::move(mods),
        });
        threads::setCurrent(ThreadRole::RENDER, "main");
        startGpu();
#ifdef __linux__
        // The driver of NVIDIA can only be loaded 26 times, because each time takes some memory that glibc never gives back. The tests start more
        // often. So it stays there, if it is there at all.
        std::ignore = dlopen("libGLX_nvidia.so.0", RTLD_NOW | RTLD_NOLOAD);
#endif
    }
    void TearDown() override {
        stopGpu();
        failForMessages();
        threads::setCurrent(ThreadRole::MAIN, "main");
        core_.reset();
    }

  private:
    std::string ring_size_ = "--gpu.upload_ring_mb=4";  // Small, so it is always full.
    std::string check_ = "--graph.check=on";            // In release builds too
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

void expectCrash(const std::function<void()>& f, std::string_view text) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const auto& dir = Paths::i().crashes();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    EXPECT_DEATH(f(), "Crash report");
    const auto reports = unwrap(getEntriesInDirectory(dir));
    ASSERT_FALSE(reports.empty());
    const auto report = unwrap(readFileString(reports.front()));
    EXPECT_TRUE(report.contains(text)) << report;
}

WithoutGpu::WithoutGpu() {
    stopGpu();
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

ImageHnd halfImage(ImageCI ci, const PixelFn& pixel) {
    std::vector<u64> pixels;
    for (u32 mip = 0; mip < ci.mips; ++mip) {
        for (u32 layer = 0; layer < ci.layers; ++layer) {
            const auto extent = mipExtent(ci.extent, mip);
            for (u32 y = 0; y < extent.y; ++y) {
                for (u32 x = 0; x < extent.x; ++x) {
                    pixels.push_back(glm::packHalf4x16(pixel(x, y, mip, layer)));
                }
            }
        }
    }
    ci.format = Fmt::RGBA16F;
    auto ret = unwrap(Gpu::i().upload(ci, toBytes(pixels)));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([](GpuFrame&) {});
    return ret;
}

std::vector<vec4f> readHalves(const Image& image, u32 mip, u32 layer) {
    std::vector<vec4f> ret;
    std::ranges::transform(readValues<u64>(image, mip, layer), std::back_inserter(ret), [](u64 pixel) { return glm::unpackHalf4x16(pixel); });
    return ret;
}

std::vector<vec4f> probe(const std::vector<Probe>& probes) {
    const auto pipeline = Pipelines::i().add<ProbePC>(ComputeCI{.name = "Probe", .shader = "shaders/probe.comp"});
    const auto results = unwrap(Gpu::i().create(BufferCI{.name = "Results", .size = probes.size() * sizeof(vec4f)}));
    runFrame([&](GpuFrame& frame) {
        const auto memory = frame.alloc<Probe>(probes.size());
        std::ranges::copy(probes, memory.cpu);
        Commands cmd{frame.cmd()};
        cmd.bind(pipeline, {.probes = memory.gpu, .results = results->address(), .first = 0, .count = as<u32>(probes.size())});
        cmd.dispatchPixels({probes.size(), 1});
    });
    return readValues<vec4f>(*results);
}

void transition(vk::CommandBuffer cmd, const Image& image, vk::ImageLayout from, vk::ImageLayout to, std::optional<u32> mip) {
    constexpr auto ALL = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite;
    const vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = ALL,
        .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .dstAccessMask = ALL,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image.vk(),
        .subresourceRange = {fmtInfo(image.format()).aspect, mip.value_or(0), mip ? 1 : image.mips(), 0, image.layers()},
    };
    cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

Canvas::Canvas(vec2u size, usize colors, bool depth) :
    size_(size) {
    ImageCI ci{.name = "Canvas", .format = Fmt::RGBA16F, .extent = size, .use = ImageUseFlagBits::TARGET};
    for (usize i = 0; i < colors; ++i) {
        colors_.push_back(unwrap(Gpu::i().create(ci)));
    }
    if (depth) {
        ci.format = Fmt::D32F;
        depth_ = unwrap(Gpu::i().create(ci));
    }
}

void Canvas::draw(const std::function<void(Commands&)>& record, const vec4f& clear_color, std::optional<f32> clear_depth) const {
    runFrame([&](GpuFrame& frame) {
        std::vector<vk::RenderingAttachmentInfo> colors;
        const auto target = [&](const Image& image, vk::ImageLayout layout, const vk::ClearValue& value) {
            transition(frame.cmd(), image, vk::ImageLayout::eUndefined, layout);
            return vk::RenderingAttachmentInfo{
                .imageView = image.view(),
                .imageLayout = layout,
                .loadOp = vk::AttachmentLoadOp::eClear,
                .storeOp = vk::AttachmentStoreOp::eStore,
                .clearValue = value,
            };
        };
        const vk::ClearValue color{.color = {.float32 = std::array{clear_color.x, clear_color.y, clear_color.z, clear_color.w}}};
        std::ranges::transform(colors_, std::back_inserter(colors),
                               [&](const ImageHnd& image) { return target(*image, vk::ImageLayout::eColorAttachmentOptimal, color); });
        vk::RenderingAttachmentInfo depth;
        if (depth_ && clear_depth) {
            depth = target(*depth_, vk::ImageLayout::eDepthAttachmentOptimal, {.depthStencil = {.depth = *clear_depth}});
        } else if (depth_) {
            depth = {
                .imageView = depth_->view(),
                .imageLayout = Image::UPLOADED,
                .loadOp = vk::AttachmentLoadOp::eLoad,
                .storeOp = vk::AttachmentStoreOp::eNone,
            };
        }
        Commands cmd{frame.cmd()};
        cmd.viewport({{}, vec2f{size_}});
        cmd.scissor({{}, vec2i{size_}});
        cmd.vk().beginRendering({
            .renderArea = {.extent = {size_.x, size_.y}},
            .layerCount = 1,
            .colorAttachmentCount = as<u32>(colors.size()),
            .pColorAttachments = colors.data(),
            .pDepthAttachment = depth_ ? &depth : nullptr,
        });
        record(cmd);
        cmd.vk().endRendering();
        for (const auto& image : colors_) {
            transition(frame.cmd(), *image, vk::ImageLayout::eColorAttachmentOptimal, Image::UPLOADED);
        }
        if (depth_ && clear_depth) {
            transition(frame.cmd(), *depth_, vk::ImageLayout::eDepthAttachmentOptimal, Image::UPLOADED);
        }
    });
}

std::vector<Corner> quad(vec2f from, vec2f to, const vec4f& color, f32 depth) {
    std::vector<Corner> ret;
    for (const vec2f pos : {from, vec2f{from.x, to.y}, to, from, to, vec2f{to.x, from.y}}) {
        ret.push_back({.pos = pos, .depth = depth, .color = color});
    }
    return ret;
}

ModFiles::ModFiles(const std::vector<std::pair<std::string, std::string>>& files, const std::string& mod) :
    dir_(testDir() / "mod" / mod) {
    for (const auto& [name, content] : files) {
        write(name, content);
    }
    tell();
}
ModFiles::~ModFiles() {
    std::filesystem::remove_all(dir_);
    std::filesystem::create_directories(dir_);
    tell();
    waitForPipelines();  // The next test has nothing to do with them.
}
void ModFiles::write(const std::string& name, std::string_view content) {
    static auto time = std::filesystem::file_time_type::clock::now();
    const auto path = dir_ / name;
    std::filesystem::create_directories(path.parent_path());
    std::ofstream{path, std::ios::binary} << content;
    std::filesystem::last_write_time(path, time += 1s);
}
void ModFiles::tell() const {
    threads::setCurrent(ThreadRole::MAIN, "main");  // Only this one may ask for changed files.
    const auto files = World::takeChanged();
    Pipelines::i().reload(files);
    if (Assets::running()) {
        Assets::i().reload(files);
    }
    threads::setCurrent(ThreadRole::RENDER, "main");
}

void waitForPipelines() {
    auto& pipelines = Pipelines::i();
    Jobs::i().wait(pipelines.load_cache_);
    for (const auto& pipeline : pipelines.pipelines_) {
        Jobs::i().wait(pipeline.last_job);
    }
    Jobs::i().wait(pipelines.save_cache_);
}
void restartPipelines() {
    pipelines_.reset();
    pipelines_.emplace();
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

// The driver and the validation layer are not built for the checks of threads, so nobody sees their own locks and counters. For the driver only
// these functions, because a copy by the card at the wrong moment is worth a report.
extern "C" const char* __tsan_default_suppressions() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "race:libVkLayer_khronos_validation.so\n"
           "race:pthread_mutex_destroy\n"
           "race:pthread_cond_destroy\n"
           "race:calloc\n"
           "race:realloc\n"
           "race:interceptor_free$\n"
           "race:interceptor_strcmp$\n"
           "race:pthread_barrier_destroy\n";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    // gtest deletes both.
    ::testing::AddGlobalTestEnvironment(new GpuEnvironment(argc, argv));
    ::testing::UnitTest::GetInstance()->listeners().Append(new Gate());
    return RUN_ALL_TESTS();
}
