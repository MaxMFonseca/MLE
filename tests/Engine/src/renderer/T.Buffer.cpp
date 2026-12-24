#include <gtest/gtest.h>

#include <cstddef>

#include "mle/renderer/Buffer.h"
#include "mle/renderer/CommandManager.h"
#include "mle/renderer/Renderer.h"
#include "mle/renderer/Types.h"

using namespace mle;  // NOLINT

TEST(Buffer, WriteStaged) {
    Buffer::CI ci{256, vk::BufferUsageFlagBits::eTransferDst, false, Buffer::CI::AllocationType::GPU_ONLY_HOST_READ};
    auto buf = Buffer::createHnd(ci);
    std::array<int, 4> arr = {1, 2, 3, 4};
    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    auto staging = buf->writeStaged(cmd, arr.data(), arr.size() * sizeof(int));
    cmd_mgr.submitOTSWait(std::move(cmd));
    void* buf_map = buf->map();
    int* int_map = as<int*>(buf_map);
    std::span<int> int_span(int_map, 4);
    EXPECT_TRUE(std::ranges::equal(int_span, arr));
}

TEST(Buffer, OwnershipTransfer) {
    Buffer::CI ci{128, vk::BufferUsageFlagBits::eTransferSrc, false, Buffer::CI::AllocationType::STAGING};
    auto buf = Buffer::createHnd(ci);
    buf->ownershipReleaseOTSAcquireOTSWait(GCmdType::TRANSFER);
    buf->ownershipReleaseOTSAcquireOTSWait(GCmdType::GRAPHICS);
    buf->ownershipReleaseOTSAcquireOTSWait(GCmdType::COMPUTE);
    EXPECT_EQ(buf->getSize(), 128);
}

TEST(Buffer, ReleaseThenAcquireOnSameQueue) {
    const Buffer::CI ci{256, vk::BufferUsageFlagBits::eTransferDst, false, Buffer::CI::AllocationType::GPU_ONLY_HOST_READ};
    auto buf = Buffer::createHnd(ci);
    std::array<int, 4> first = {1, 2, 3, 4};
    std::array<int, 4> second = {5, 6, 7, 8};
    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    auto first_staging = buf->writeStaged(cmd, first.data(), first.size() * sizeof(int));
    buf->ownershipRelease(cmd, cmd.queueDataIdx());
    buf->ownershipAcquire(cmd);
    EXPECT_EQ(buf->queue_data_idx_, cmd.queueDataIdx());
    // The acquire is the only thing ordering these two writes.
    auto second_staging = buf->writeStaged(cmd, second.data(), second.size() * sizeof(int));
    cmd_mgr.submitOTSWait(std::move(cmd));
    const std::span<int> int_span(as<int*>(buf->map()), 4);
    EXPECT_TRUE(std::ranges::equal(int_span, second));
}

TEST(Buffer, DescriptorInfoOfSlice) {
    const Buffer::CI ci{512, vk::BufferUsageFlagBits::eUniformBuffer, false, Buffer::CI::AllocationType::STAGING};
    auto buf = Buffer::createHnd(ci);
    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::GRAPHICS);
    const auto info = buf->makeDescriptorInfo(cmd, 128, 256);
    cmd_mgr.submitOTSWait(std::move(cmd));
    EXPECT_EQ(info.range, 128);
    EXPECT_EQ(info.offset, 256);
}

TEST(Buffer, CopyBetweenBuffers) {
    Buffer::CI ci_src{64, vk::BufferUsageFlagBits::eTransferSrc, false, Buffer::CI::AllocationType::STAGING};
    Buffer::CI ci_dst{64, vk::BufferUsageFlagBits::eTransferDst, false, Buffer::CI::AllocationType::GPU_ONLY_HOST_READ};
    auto src = Buffer::createHnd(ci_src);
    auto dst = Buffer::createHnd(ci_dst);

    std::array<int, 4> arr = {10, 20, 30, 40};
    src->write(arr.data(), 2 * sizeof(int));
    src->write(&arr[2], 2 * sizeof(int), 2 * sizeof(int));
    auto& cmd_mgr = Renderer::i().cmdMgr();
    auto cmd = cmd_mgr.getOTS(GCmdType::TRANSFER);
    dst->copy(cmd, src.get(), arr.size() * sizeof(int));
    cmd_mgr.submitOTSWait(std::move(cmd));
    int* int_map = as<int*>(dst->map());
    std::span<int> int_span(int_map, 4);
    EXPECT_TRUE(std::ranges::equal(int_span, arr));
}
