#include <string>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/core/Threads.h"
#include "mle/render/PacketQueue.h"
#include "mle/render/Renderer.h"

namespace {
/// One thread plays both sides. Texts show the value and the step.
class PacketQueueTest : public ::testing::Test {
  protected:
    ServiceScope<Renderer> renderer_{Renderer::CI{.thread = false}};
    PacketQueue<int> queue_;

    static u64 publish(u64 step) {
        auto& packet = Renderer::i().packet();
        packet.time.step = step;
        const u64 number = packet.number;
        Renderer::i().publish();
        return number;
    }
    std::string receive(u64 number) {
        FramePacket packet;
        packet.number = number;
        std::string ret;
        threads::setCurrent(ThreadRole::RENDER, "main");
        queue_.receive(packet, [&](int value, u64 step) { ret += fmt::format("{}@{} ", value, step); });
        threads::setCurrent(ThreadRole::MAIN, "main");
        return ret;
    }
};
}  // namespace

TEST_F(PacketQueueTest, EachThingArrivesOnceWithItsPacket) {
    queue_.send(1);
    const u64 first = publish(10);
    queue_.send(2);  // The render thread still has the first packet, which knows nothing of this one.
    EXPECT_EQ(receive(first), "1@0 ");
    EXPECT_EQ(receive(first), "");
    const u64 second = publish(11);
    EXPECT_EQ(receive(first), "");
    EXPECT_EQ(receive(second), "2@10 ");
    EXPECT_EQ(receive(second), "");
}

TEST_F(PacketQueueTest, NothingIsLostWithPacketsThatAreSkipped) {
    u64 last = 0;
    for (int i = 0; i < 3; ++i) {
        queue_.send(i);
        queue_.send(i + 10);
        last = publish(as<u64>(i) + 1);
    }
    queue_.send(99);
    EXPECT_EQ(receive(last), "0@0 10@0 1@1 11@1 2@2 12@2 ");
}

TEST_F(PacketQueueTest, NeedsNoMemoryAfterSomeFrames) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only debug builds count";
    }
    FramePacket packet;
    int received = 0;
    const auto frames = [&](int count) {
        for (int i = 0; i < count; ++i) {
            queue_.send(i);
            packet.number = publish(as<u64>(i));
            threads::setCurrent(ThreadRole::RENDER, "main");
            queue_.receive(packet, [&](int /*value*/, u64 /*step*/) { ++received; });
            threads::setCurrent(ThreadRole::MAIN, "main");
        }
    };
    frames(5);
    const u32 before = threadAllocations();
    frames(100);
    EXPECT_EQ(threadAllocations(), before);
    EXPECT_EQ(received, 105);
}
