#include <chrono>
#include <memory>

#include "TestUtils.h"
#include "mle/render/Renderer.h"

namespace {
/// When the picture after the first one comes, in pictures per second. Between the two times it comes with the next packet.
struct NextPictureTest : public ::testing::Test {
    FramePacket packet;
    Renderer::Pace pace{.max_fps_background = 30};

    NextPictureTest() {
        packet.number = 1;
        packet.time.rate = 60.0;
        packet.alpha = 0.2F;
        packet.window.focused = true;
        packet.window.visible = true;
        packet.window.refresh_rate = 144.0F;
    }

    void expect(f64 fastest, f64 slowest) const {
        const Renderer::Clock::time_point start{1h};
        const auto ms = [&](Renderer::Clock::time_point time) { return std::chrono::duration<f64, std::milli>{time - start}.count(); };
        const auto next = Renderer::nextPicture(start, packet, pace);
        EXPECT_NEAR(ms(next.earliest), 1'000.0 / fastest, 1e-3);
        EXPECT_NEAR(ms(next.latest), 1'000.0 / slowest, 1e-3);
    }
};
constexpr f64 AT_ONCE = 1e9;
}  // namespace

TEST_F(NextPictureTest, ComesWithTheNextPacketWhenNothingMoves) {
    expect(AT_ONCE, 10.0);
    pace.uploading = true;
    expect(AT_ONCE, 50.0);
}

TEST_F(NextPictureTest, ComesWithTheScreenWhileSomethingMoves) {
    packet.moving = true;
    expect(144.0, 144.0);
    // Nothing else can be seen until the next packet comes.
    packet.alpha = 1.0F;
    expect(144.0, 10.0);
    packet.alpha = 0.2F;
    packet.time.rate = 0.0;
    expect(AT_ONCE, 10.0);
    packet.time.rate = 60.0;
    for (const f32 rate : {0.0F, 59.94F, 60.0F, 60.1F}) {  // There is a packet for each picture.
        packet.window.refresh_rate = rate;
        expect(AT_ONCE, 10.0);
    }
}

/// The world was moving in all packets that are used again. The menu after it does not.
TEST(NextPacket, MovesOnlyWhenSomebodySaysSo) {
    const ServiceScope<Renderer> renderer{Renderer::CI{.thread = false}};
    for (int i = 0; i < 5; ++i) {
        EXPECT_FALSE(Renderer::i().packet().moving);
        Renderer::i().packet().moving = true;
        Renderer::i().publish();
    }
}

/// The world is gone, and the menu after it has other values.
TEST(NextPacket, LetsGoOfWhatNobodyPutsInAnyMore) {
    const ServiceScope<Renderer> renderer{Renderer::CI{.thread = false}};
    const auto shared = std::make_shared<int>();
    const auto publish = [&](int count, bool with_value) {
        for (int i = 0; i < count; ++i) {
            if (with_value) {
                Renderer::i().packet().add(shared);
            }
            Renderer::i().publish();
        }
    };
    publish(5, true);
    EXPECT_GT(shared.use_count(), 1);
    publish(200, false);
    EXPECT_EQ(shared.use_count(), 1);
}

TEST_F(NextPictureTest, KeepsTheLimitsOfThePlayer) {
    for (const bool moving : {false, true}) {
        packet.moving = moving;
        packet.window.focused = true;
        pace.max_fps = 100;
        expect(100.0, moving ? 100.0 : 10.0);
        packet.window.focused = false;
        expect(30.0, moving ? 30.0 : 10.0);
        pace.max_fps = 20;
        expect(20.0, moving ? 20.0 : 10.0);
        pace.max_fps_background = 0;
        expect(20.0, moving ? 20.0 : 10.0);
        pace.max_fps = 1;
        expect(10.0, 10.0);
        pace.max_fps_background = 30;
    }
    packet.window.focused = true;
    pace.max_fps = 1'000;  // More than the screen can show
    expect(144.0, 144.0);
}

/// With vsync the screen sets the pace, and a clock of our own would miss pictures. It only holds back drivers that do not wait for the screen.
TEST_F(NextPictureTest, LeavesThePaceToTheScreen) {
    pace.vsync = true;
    expect(288.0, 10.0);
    packet.moving = true;
    expect(288.0, 288.0);
    pace.max_fps = 144;  // Who sets this wants what the screen can show.
    expect(288.0, 288.0);
    pace.max_fps = 100;
    expect(100.0, 100.0);
    pace.max_fps = 0;
    packet.window.refresh_rate = 0.0F;  // The system does not say.
    expect(AT_ONCE, 10.0);
}

/// Otherwise the driver has a full queue of pictures, and all of them wait.
TEST_F(NextPictureTest, IsALittleSlowerThanTheScreenWithLowLatency) {
    pace.vsync = true;
    pace.low_latency = true;
    packet.moving = true;
    expect(138.24, 138.24);
    packet.window.refresh_rate = 60.0F;
    expect(59.0, 10.0);
    pace.max_fps = 30;
    expect(30.0, 10.0);
    pace.max_fps = 0;
    pace.vsync = false;  // Nothing waits then.
    expect(AT_ONCE, 10.0);
}

/// There is nothing before the first one, and it must not come late.
TEST_F(NextPictureTest, WaitsForTheFirstPacket) {
    packet = {};
    expect(AT_ONCE, 10.0);
}

TEST_F(NextPictureTest, IsRareWhenNobodyCanSeeTheWindow) {
    packet.moving = true;
    packet.window.visible = false;
    pace.max_fps = 144;
    expect(10.0, 10.0);
    pace.uploading = true;  // Whoever loads does not have to wait longer.
    expect(50.0, 50.0);
}
