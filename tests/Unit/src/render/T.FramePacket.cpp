#include <memory>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/render/FramePacket.h"

namespace {
struct Fog {
    f32 height = 0.0F;
};
struct Snow {  // The same bytes, but something else
    f32 height = 0.0F;
};
struct Grass {
    std::vector<vec2f> blades;
};
}  // namespace

TEST(FramePacket, HasOneValueOfEachType) {
    FramePacket packet;
    packet.number = 1;
    EXPECT_EQ(packet.find<Fog>(), nullptr);
    packet.add(Fog{.height = 1.0F});
    packet.add(Snow{.height = 2.0F});
    ASSERT_NE(packet.find<Fog>(), nullptr);
    EXPECT_EQ(packet.find<Fog>()->height, 1.0F);
    EXPECT_EQ(packet.find<Snow>()->height, 2.0F);
    EXPECT_EQ(packet.find<Grass>(), nullptr);
    packet.add(Fog{.height = 3.0F});
    EXPECT_EQ(packet.find<Fog>()->height, 3.0F);
}

/// The render thread must not draw the grass of the world in the menu.
TEST(FramePacket, ForgetsItsValuesButNotTheirMemory) {
    FramePacket packet;
    packet.number = 1;
    packet.reuse<Grass>().blades.assign(1'000, vec2f{1.0F});
    const auto* memory = packet.find<Grass>()->blades.data();

    packet.number = 4;
    EXPECT_EQ(packet.find<Grass>(), nullptr);
    const u32 before = threadAllocations();
    packet.reuse<Grass>().blades.assign(500, vec2f{2.0F});
    EXPECT_EQ(threadAllocations(), before);
    ASSERT_NE(packet.find<Grass>(), nullptr);
    EXPECT_EQ(packet.find<Grass>()->blades, std::vector(500, vec2f{2.0F}));
    EXPECT_EQ(packet.find<Grass>()->blades.data(), memory);
}

TEST(FramePacket, DestroysItsValues) {
    const auto shared = std::make_shared<int>();
    {
        FramePacket packet;
        packet.add(shared);
        packet.add(shared);
        EXPECT_EQ(shared.use_count(), 2);
    }
    EXPECT_EQ(shared.use_count(), 1);
}
