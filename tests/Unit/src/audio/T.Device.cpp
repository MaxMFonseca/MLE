#include <thread>

#include "AudioTest.h"
#include "mle/audio/Device.h"
#include "mle/external/Miniaudio.h"

using namespace mle::audio;
using namespace std::chrono_literals;

namespace {
/// miniaudio has a silent device that takes sound at the right speed. Here it is the sound card.
const std::vector<i32> CARD{ma_backend_null};
const std::vector<i32> NO_CARD{};

/// A sound card takes its time, so this waits until a voice has moved on.
testing::AssertionResult goesOn(Mixer& mixer, VoiceId id) {
    const u64 before = mixer.position(id);
    for (const auto start = Device::Clock::now(); Device::Clock::now() - start < 20s; std::this_thread::yield()) {
        if (mixer.position(id) != before) {
            return testing::AssertionSuccess();
        }
    }
    return testing::AssertionFailure() << "nobody has asked for sound";
}
}  // namespace

TEST(Device, WithoutASoundCardEverythingGoesOnSilently) {
    const auto sound = steady(10'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .loop = true});
    mixer.update();
    const Device::Clock::time_point now{};
    for (const auto& backends : {NO_CARD, std::vector<i32>{ma_backend_custom}}) {
        Device device{mixer};
        device.backends_ = backends;
        device.update(now);
        EXPECT_TRUE(device.isSilent());
        EXPECT_TRUE(goesOn(mixer, id));
        device.update(now + 5s);
        EXPECT_TRUE(goesOn(mixer, id));
    }
}

TEST(Device, SoundComesBackWhenACardIsPluggedInAgain) {
    const auto sound = steady(10'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .loop = true});
    mixer.update();
    const Device::Clock::time_point now{};
    Device device{mixer};
    device.backends_ = CARD;
    device.update(now);
    EXPECT_FALSE(device.isSilent());
    EXPECT_TRUE(goesOn(mixer, id));

    // A lost device stops by itself.
    device.backends_ = NO_CARD;
    ma_device_stop(device.device_.get());
    device.update(now + 1s);
    device.update(now + 2s);
    EXPECT_TRUE(device.isSilent());
    EXPECT_TRUE(goesOn(mixer, id));

    device.backends_ = CARD;
    device.update(now + 2'500ms);
    EXPECT_TRUE(device.isSilent()) << "it does not look for one all the time, because that is slow";
    device.update(now + 4s);
    EXPECT_FALSE(device.isSilent());
    EXPECT_TRUE(goesOn(mixer, id));
}

TEST(Device, AMomentWithoutSoundIsNotALostCard) {
    const auto sound = steady(10'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .loop = true});
    mixer.update();
    const Device::Clock::time_point now{};
    Device device{mixer};
    device.backends_ = CARD;
    device.update(now);
    EXPECT_TRUE(goesOn(mixer, id));
    device.update(now + 5s);
    // This is what happens when the player chooses other headphones.
    device.backends_ = NO_CARD;
    ma_device_stop(device.device_.get());
    device.update(now + 5'400ms);
    ma_device_start(device.device_.get());
    EXPECT_TRUE(goesOn(mixer, id));
    device.update(now + 7s);
    EXPECT_FALSE(device.isSilent()) << "it would be if the card had been opened again";
}

TEST(Device, ACardThatNeverWantsSoundAgainIsLost) {
    const auto sound = steady(10'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .loop = true});
    mixer.update();
    const Device::Clock::time_point now{};
    Device device{mixer};
    device.backends_ = CARD;
    device.update(now);
    // When the sound server of Linux dies, miniaudio still thinks that all is well.
    auto* card = device.device_.get();
    ma_device_stop(card);
    card->onData = [](ma_device*, void*, const void*, ma_uint32) {};
    ma_device_start(card);
    device.calls_ = 0;
    device.backends_ = NO_CARD;
    device.update(now + 2s);
    EXPECT_FALSE(device.isSilent()) << "some need a while to wake up";
    device.update(now + 4s);
    EXPECT_TRUE(device.isSilent());
    EXPECT_TRUE(goesOn(mixer, id));
}
