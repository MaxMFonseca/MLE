#include <algorithm>
#include <array>
#include <mutex>
#include <utility>
#include <vector>

#include "GpuTest.h"
#include "mle/core/Threads.h"

namespace {
/// The driver of the tests never puts anything into a cache. This one stands in front of it and does: a few bytes for each pipeline.
class CachingDriver final {
  public:
    MLE_NO_COPY_MOVE(CachingDriver)
    CachingDriver() {
        waitForPipelines();
        auto& functions = VULKAN_HPP_DEFAULT_DISPATCHER;
        real_ = functions;
        functions.vkCreatePipelineCache = create;
        functions.vkGetPipelineCacheData = read;
        functions.vkCreateComputePipelines = compile;
        functions.vkCreateGraphicsPipelines = compileGraphics;
        content_.clear();
        given_.clear();
        refuses_ = false;
        grows_ = 0;
    }
    ~CachingDriver() {
        waitForPipelines();
        VULKAN_HPP_DEFAULT_DISPATCHER = real_;
    }

    /// What it got at the last start
    [[nodiscard]] static const Bytes& given() { return given_; }
    /// What it had at the end before that
    [[nodiscard]] static const Bytes& last() { return last_; }
    [[nodiscard]] static Bytes content() {
        std::scoped_lock lock(mutex_);
        return content_;
    }
    /// Until the end of the scope, it takes no data from a file.
    static void refuse() { refuses_ = true; }
    /// So many times, another thread compiles something just after somebody has asked for the size.
    static void grow(u32 times) { grows_ = times; }
    static void add(u8 byte) {
        std::scoped_lock lock(mutex_);
        content_.insert(content_.end(), 1000, byte);
    }

  private:
    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device, const VkPipelineCacheCreateInfo* info, const VkAllocationCallbacks* memory,
                                                 VkPipelineCache* cache) {
        std::scoped_lock lock(mutex_);
        const auto* data = as<const u8*>(info->pInitialData);
        given_.assign(data, data + info->initialDataSize);
        if (refuses_ && !given_.empty()) {
            return VK_ERROR_INITIALIZATION_FAILED;
        }
        last_ = std::exchange(content_, given_);
        auto empty = *info;
        empty.initialDataSize = 0;
        return real_.vkCreatePipelineCache(device, &empty, memory, cache);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL read(VkDevice /*device*/, VkPipelineCache /*cache*/, usize* size, void* data) {
        EXPECT_NE(threads::currentRole(), ThreadRole::RENDER) << "That would be a hitch.";
        std::scoped_lock lock(mutex_);
        if (data != nullptr) {
            *size = std::min(*size, content_.size());
            std::ranges::copy_n(content_.begin(), as<i64>(*size), as<u8*>(data));
            return *size == content_.size() ? VK_SUCCESS : VK_INCOMPLETE;
        }
        *size = content_.size();
        if (grows_ > 0) {
            --grows_;
            content_.insert(content_.end(), 1000, 9);
        }
        return VK_SUCCESS;
    }
    static VKAPI_ATTR VkResult VKAPI_CALL compile(VkDevice device, VkPipelineCache cache, u32 count, const VkComputePipelineCreateInfo* infos,
                                                  const VkAllocationCallbacks* memory, VkPipeline* pipelines) {
        EXPECT_NE(cache, nullptr);
        add(7);
        return real_.vkCreateComputePipelines(device, cache, count, infos, memory, pipelines);
    }

    static VKAPI_ATTR VkResult VKAPI_CALL compileGraphics(VkDevice device, VkPipelineCache cache, u32 count, const VkGraphicsPipelineCreateInfo* infos,
                                                          const VkAllocationCallbacks* memory, VkPipeline* pipelines) {
        EXPECT_NE(cache, nullptr);
        add(8);
        return real_.vkCreateGraphicsPipelines(device, cache, count, infos, memory, pipelines);
    }

  private:
    static inline vk::detail::DispatchLoaderDynamic real_;
    static inline std::mutex mutex_;
    static inline Bytes content_;
    static inline Bytes given_;
    static inline Bytes last_;
    static inline bool refuses_ = false;
    static inline u32 grows_ = 0;
};

/// What the driver gets at a start with this file
Bytes startWith(const Path& path) {
    const PipelineCache cache{path};
    EXPECT_TRUE(cache.vk());
    return CachingDriver::given();
}
}  // namespace

TEST(PipelineCache, TheNextStartHasWhatThisOneHasCompiled) {
    const auto path = Paths::i().user() / "pipeline_cache";
    const auto as_main_thread = [](void (*f)()) {
        threads::setCurrent(ThreadRole::MAIN, "main");
        f();
        waitForPipelines();
        threads::setCurrent(ThreadRole::RENDER, "main");
    };
    const auto start = [&] { as_main_thread(restartPipelines); };
    const auto add = [](f64 quality) {
        return Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Cached", .shader = "shaders/constants.comp", .constants = {{"QUALITY", quality}}});
    };
    start();
    std::filesystem::remove(path);
    std::filesystem::remove(Path{path} += ".bak");
    {
        const CachingDriver driver;
        start();
        EXPECT_EQ(add(1).waitReady(), Result::OK);
        const GraphicsCI drawn{.name = "Cached", .vert = "shaders/corners.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA8}};
        EXPECT_EQ(Pipelines::i().add<CornersPC>(drawn).waitReady(), Result::OK);
        as_main_thread(waitForPipelines);
        const auto content = CachingDriver::content();
        EXPECT_EQ(content.size(), 2000U);
        EXPECT_EQ(startWith(path), content) << "It is written after the loading already, because the game may crash later.";

        EXPECT_EQ(add(2).waitReady(), Result::OK);
        start();
        EXPECT_EQ(add(1).waitReady(), Result::OK);
        EXPECT_EQ(CachingDriver::given().size(), content.size() + 1000);

        for (u32 i = 0; i < 50; ++i) {
            (void)add(3 + i);
        }
        EXPECT_EQ(add(3).waitReady(), Result::OK);
        start();  // In the middle of the others
        EXPECT_GT(CachingDriver::given().size(), content.size() + 1000);
        EXPECT_EQ(CachingDriver::given(), CachingDriver::last());
        start();
    }
    std::filesystem::remove(path);
}

TEST(PipelineCache, CanGrowWhileItIsWritten) {
    const CachingDriver driver;
    const TempDir dir;
    threads::setCurrent(ThreadRole::MAIN, "main");
    {
        PipelineCache cache{dir / "cache"};
        CachingDriver::add(1);
        CachingDriver::grow(3);
        cache.save();
        const auto content = CachingDriver::content();
        EXPECT_EQ(content.size(), 4000U);
        EXPECT_EQ(startWith(dir / "cache"), content);
    }
    threads::setCurrent(ThreadRole::RENDER, "main");
}

TEST(PipelineCache, IsOnlyWrittenWhenThereIsSomethingNew) {
    const CachingDriver driver;
    const TempDir dir;
    const auto path = dir / "cache";
    threads::setCurrent(ThreadRole::MAIN, "main");
    {
        PipelineCache cache{path};
        cache.save();
        EXPECT_FALSE(std::filesystem::exists(path));
        CachingDriver::add(1);
        cache.save();
        EXPECT_TRUE(std::filesystem::exists(path));
        std::filesystem::remove(path);
        cache.save();
        EXPECT_FALSE(std::filesystem::exists(path));
        CachingDriver::add(2);
        cache.save();
    }
    {
        PipelineCache cache{path};
        std::filesystem::remove(path);
        cache.save();
        EXPECT_FALSE(std::filesystem::exists(path));
    }
    threads::setCurrent(ThreadRole::RENDER, "main");
}

TEST(PipelineCache, ADriverThatRefusesTheFileGetsANewOne) {
    const CachingDriver driver;
    const TempDir dir;
    const auto path = dir / "cache";
    threads::setCurrent(ThreadRole::MAIN, "main");
    {
        PipelineCache cache{path};
        CachingDriver::add(1);
        cache.save();
    }
    CachingDriver::refuse();
    {
        PipelineCache cache{path};
        ASSERT_TRUE(cache.vk());
        CachingDriver::add(2);  // As many bytes as in the old file
        cache.save();
    }
    threads::setCurrent(ThreadRole::RENDER, "main");
    EXPECT_EQ(unwrap(readFileBytes(path)).back(), 2);
}

TEST(PipelineCache, AFileThatDoesNotFitIsIgnored) {
    const CachingDriver driver;
    const TempDir dir;
    const auto path = dir / "cache";
    threads::setCurrent(ThreadRole::MAIN, "main");
    {
        PipelineCache cache{path};
        CachingDriver::add(1);
        cache.save();
    }
    threads::setCurrent(ThreadRole::RENDER, "main");
    const auto good = unwrap(readFileBytes(path));
    EXPECT_EQ(startWith(path).size(), 1000U);

    const auto expect_nothing = [&](const Bytes& file, const std::string& what) {
        check(writeFileAtomic(path, file));
        EXPECT_EQ(startWith(path).size(), 0U) << what;
    };
    for (usize size = 0; size < good.size(); size += 1 + (size / 3)) {
        expect_nothing(Bytes(good.begin(), good.begin() + as<isize>(size)), fmt::format("{} bytes", size));
    }
    for (usize i = 0; i < good.size(); i += 1 + (i / 5)) {
        auto damaged = good;
        damaged[i] ^= 0x10U;
        expect_nothing(damaged, fmt::format("Byte {}", i));
    }
    auto longer = good;
    longer.push_back(0);
    expect_nothing(longer, "Too long");

    // The same file with another card or driver
    check(writeFileAtomic(path, good));
    auto& props = Gpu::i().card_.props;
    const auto before = props;
    const auto expect_foreign = [&](const std::string& what) {
        EXPECT_EQ(startWith(path).size(), 0U) << what;
        props = before;
    };
    ++props.vendorID;
    expect_foreign("Vendor");
    ++props.deviceID;
    expect_foreign("Card");
    ++props.driverVersion;
    expect_foreign("Driver");
    ++props.pipelineCacheUUID[VK_UUID_SIZE - 1];
    expect_foreign("Cache");
    EXPECT_EQ(startWith(path).size(), 1000U);
}
