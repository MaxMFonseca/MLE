#include "GpuTest.h"

// Mistakes on purpose: without these messages nobody would notice a wrong setup of the validation layer.

TEST(Validation, NoticesAMissingBarrier) {
    auto& gpu = Gpu::i();
    const BufferCI ci{.name = "Buffer", .size = 100};
    const auto a = unwrap(gpu.create(ci));
    const auto b = unwrap(gpu.create(ci));
    const auto c = unwrap(gpu.create(ci));
    runFrame([&](GpuFrame& frame) {
        copy(frame.cmd(), a->vk(), 0, b->vk(), 0, 100);
        copy(frame.cmd(), b->vk(), 0, c->vk(), 0, 100);
    });
    expectMessage("SYNC-HAZARD-READ-AFTER-WRITE");
}

TEST(Validation, NoticesAMissingBarrierBetweenTwoFrames) {
    auto& gpu = Gpu::i();
    const BufferCI ci{.name = "Buffer", .size = 4'000'000};
    const auto a = unwrap(gpu.create(ci));
    const auto b = unwrap(gpu.create(ci));
    const auto c = unwrap(gpu.create(ci));
    GpuPoint first;
    // It is only a mistake while the first frame runs, so the first frame gets longer until it still runs after the second one is submitted.
    for (u32 copies = 1; gpu.done(first); copies *= 2) {
        first = runFrame([&](GpuFrame& frame) {
            for (u32 i = 0; i < copies; ++i) {
                barrier(frame.cmd());
                copy(frame.cmd(), a->vk(), 0, b->vk(), 0, ci.size);
            }
        });
        runFrame([&](GpuFrame& frame) { copy(frame.cmd(), b->vk(), 0, c->vk(), 0, ci.size); });
    }
    expectMessage("SYNC-HAZARD-READ-AFTER-WRITE");
}

TEST(Validation, NoticesAMissingUse) {
    const auto image = unwrap(Gpu::i().create(ImageCI{.name = "Not a target", .format = Fmt::RGBA8, .extent = {8, 8}}));
    runFrame([&](GpuFrame& frame) { clear(frame.cmd(), *image); });
    expectMessage("VUID-");
}

TEST(Validation, ManyOldMistakesDoNotHideANewOne) {
    const auto a = unwrap(Gpu::i().create(BufferCI{.name = "Old", .size = 100}));
    const auto b = unwrap(Gpu::i().create(BufferCI{.name = "New", .size = 100}));
    runFrame([&](GpuFrame& frame) {
        for (u32 i = 0; i < 300; ++i) {
            copy(frame.cmd(), a->vk(), 0, a->vk(), 0, 100);
        }
        copy(frame.cmd(), b->vk(), 1000, a->vk(), 0, 100);
    });
    expectMessage("VkCopyBufferInfo2-srcOffset");
    expectMessage("VkCopyBufferInfo2");
    expectMessage("SYNC-HAZARD");
}
