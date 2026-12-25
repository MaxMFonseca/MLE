#include <SDL3/SDL_hints.h>

#include "GpuTest.h"
#include "mle/core/Console.h"
#include "mle/core/Paths.h"
#include "mle/gpu/Readback.h"
#include "mle/utils/File.h"

TEST(Gpu, StopsWhileUploadsAreOnTheirWay) {
    const WithoutGpu stopped;
    for (u32 i = 0; i < 6; ++i) {
        const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
        ASSERT_EQ(scope.result(), Result::OK);
        for (u32 j = 0; j < 100; ++j) {
            (void)unwrap(Gpu::i().upload(BufferCI{.name = "Never seen"}, Bytes(500'000)));
            (void)unwrap(Gpu::i().upload(BufferCI{.name = "Never seen"}, Bytes(10)));
        }
        for (u32 j = 0; j < i; ++j) {
            runFrame([](GpuFrame& frame) { (void)frame.alloc<u8>(1000); });
        }
    }
}

TEST(Gpu, SaysWhatToDoWithoutVulkan) {
    const WithoutGpu stopped;
    SDL_SetHint(SDL_HINT_VULKAN_LIBRARY, "/nowhere/vulkan");
    {
        const ServiceScope<Gpu> scope{Gpu::CI{.headless = true}};
        EXPECT_TRUE(isError(scope.result()));
        EXPECT_FALSE(Gpu::running());
        EXPECT_TRUE(Gpu::error().contains("Vulkan was not found") && Gpu::error().contains("driver")) << Gpu::error();
    }
    SDL_ResetHint(SDL_HINT_VULKAN_LIBRARY);
}

TEST(Gpu, ValidationIsOnlyNeededWhenItIsRequired) {
    const WithoutGpu stopped;
    const ScopedEnv no_layers{"VK_LAYER_PATH", "/nowhere"};
    {
        const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
        EXPECT_TRUE(isError(scope.result()));
        EXPECT_TRUE(Gpu::error().contains("validation layer")) << Gpu::error();
    }
    const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::AUTO}};
    EXPECT_EQ(scope.result(), Result::OK);
    EXPECT_TRUE(Gpu::error().empty());
}

TEST(Gpu, RunsOnTheBestCardWhenTheWantedOneIsNotThere) {
    const WithoutGpu stopped;
    const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .device = "Voodoo 2"}};
    EXPECT_EQ(scope.result(), Result::OK);
}

TEST(Gpu, ReportHasTheCardAndItsLimits) {
    const auto path = Paths::i().user() / "gpu_report.txt";
    std::filesystem::remove(path);
    ASSERT_EQ(Console::i().run("gpu.report"), Result::OK);
    const auto text = unwrap(readFileString(path));
    const auto& card = Gpu::i().card();
    EXPECT_TRUE(text.contains(card.name())) << text;
    EXPECT_TRUE(text.contains(std::string_view{card.props12.driverInfo})) << text;
    EXPECT_TRUE(text.contains(fmt::format("maxImageDimension2D: {}", card.props.limits.maxImageDimension2D))) << text;
    EXPECT_TRUE(text.contains("Missing: nothing")) << text;
}

// The card has crashed, or there was no memory for its work. Everything after it could be wrong, so there is no way on.
TEST(Gpu, StopsAfterAFailedSubmit) {
    const WithoutGpu stopped;
    for (const auto error : {vk::Result::eErrorDeviceLost, vk::Result::eErrorOutOfDeviceMemory}) {
        bool gone = false;
        bool asks_why = false;
        {
            const ServiceScope<Gpu> scope{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
            ASSERT_EQ(scope.result(), Result::OK);
            auto& gpu = Gpu::i();
            asks_why = error == vk::Result::eErrorDeviceLost && gpu.extras_.device_fault;
            const auto buffer = unwrap(gpu.upload(BufferCI{.name = "Before"}, Bytes(100)));
            const auto before = unwrap(gpu.waitUploads(FOREVER));

            const OnSubmit fail{[error](const vk::SubmitInfo2&) { return error; }};
            check(gpu.beginFrame(FOREVER));
            gpu.retire([&gone] { gone = true; });
            EXPECT_EQ(gpu.endFrame().error_or(Result::OK), Result::DEVICE_LOST);
            EXPECT_EQ(gpu.beginFrame(FOREVER), Result::DEVICE_LOST);
            EXPECT_EQ(gpu.queue().submit({}).error_or(Result::OK), Result::DEVICE_LOST);
            EXPECT_EQ(gpu.wait({.queue = QueueId::GRAPHICS, .value = max<u64>()}), Result::DEVICE_LOST);
            EXPECT_EQ(gpu.wait(before), Result::OK);
            const auto after = unwrap(gpu.upload(BufferCI{.name = "After"}, Bytes(100)));
            EXPECT_EQ(gpu.waitUploads(FOREVER).error_or(Result::OK), Result::DEVICE_LOST);
            EXPECT_EQ(readback(*buffer).error_or(Result::OK), Result::DEVICE_LOST);
            EXPECT_FALSE(after->ready());
            EXPECT_FALSE(gone);  // Work that was submitted before can still use it.
        }
        EXPECT_TRUE(gone);
        if (asks_why) {
            expectMessage("VUID-vkGetDeviceFaultInfoEXT-device-07336");  // The driver knows that the card still works.
        }
    }
}
