#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <string_view>
#include <thread>

#include "Picture.h"
#include "TestUtils.h"
#include "mle/Engine.h"
#include "mle/assets/Assets.h"
#include "mle/core/Threads.h"
#include "mle/gpu/VulkanInstance.h"

/// The command line, for example --gpu.validation. main() writes it.
inline int argc_ = 0;
inline char** argv_ = nullptr;

/// The program that starts the engine in tests. The files of its game are in testDir() / "game".
inline Core::CI coreCI() {
    std::filesystem::create_directories(testDir() / "game");
    return {.argc = argc_, .argv = argv_, .name = "EngineTests", .version = "1.4", .layers = {{.name = "game", .path = testDir() / "game", .watched = true}}};
}

/// Each message of the validation layer since the last call is a failure.
inline void failForMessages() {
    for (const auto& message : takeValidationMessages()) {
        ADD_FAILURE() << "Message of the validation layer: " << message.id << "\n" << message.text;
    }
}

/// A test with the whole engine, but without a window and a sound card. It has a clock of its own, so 600 frames are ten seconds of the game and take
/// a moment. One engine is there for all tests of a suite. The processor draws the pictures when it has a driver for that, like lavapipe, so they are
/// the same on every computer.
///
/// TEST_F(Arena, TheDoorOpens) {
///     open(std::make_unique<World>(seen_));
///     input(input::EventType::PRESS, "e");
///     frames(60);
///     EXPECT_TRUE(seen_.door_is_open);
///     EXPECT_PICTURE("arena/open_door", 2);
/// }
class EngineTest : public ::testing::Test {
  protected:
    static void SetUpTestSuite() {
        engine_ = std::make_unique<Engine>(coreCI(), EngineMode::TEST);
        ASSERT_TRUE(engine_->running()) << engine_->error();
        resize(SIZE);
    }
    static void TearDownTestSuite() {
        engine_.reset();
        failForMessages();
    }

    void TearDown() override {
        closeLayers();
        input({.type = input::EventType::RELEASE});  // Everything that is still held
        resize(SIZE);
        frames(1);
        failForMessages();
    }

    /// Every layer of the test is gone after this. A test needs it when they use its own variables in draw(), stop() or the destructor, or draw a GamePass
    /// that belongs to the test.
    static void closeLayers() {
        open(std::make_unique<Layer>());
        const auto& layers = Client::i().layers_;
        do {
            frames(1);
        } while (!layers.cancelled_.empty() || !layers.gone_.empty());
    }

    /// Returns when the layer has started or has failed. Its first step comes with the next frame.
    static void open(std::unique_ptr<Layer> layer, Client::OpenOptions options = {}) {
        Client::i().open(std::move(layer), std::move(options));
        auto& layers = Client::i().layers_;
        layers.change(Renderer::i().current());
        while (layers.loading() != nullptr) {
            std::this_thread::yield();
            Jobs::i().runLane(JobLane::MAIN);
            draw();  // It may wait for an upload or for a job of the render thread.
            Assets::i().beginFrame();
            layers.change(Renderer::i().current());
        }
    }

    static constexpr std::chrono::nanoseconds FRAME = 16'666'667ns;

    /// Exactly this many turns of the main loop, each 1/60 s after the one before, and a picture after each one.
    static void frames(u32 count) {
        for (u32 i = 0; i < count; ++i) {
            now_ += FRAME;
            Client::i().turn(now_);
            draw();
        }
    }

    /// The size of the window that is not there, from the next frame on until the end of the test. With 0 it cannot be seen, and there are no pictures.
    static void resize(vec2u size) { Renderer::i().resize(size); }
    static constexpr vec2u SIZE{640, 360};

    /// What the last frame looks like. See EXPECT_PICTURE too.
    static Picture picture() { return lastPicture(); }

    /// What the player does before the next frame. Names are those of the bindings: "w", "mouse_left", "pad:a".
    static void input(input::EventType type, std::string_view source) {
        const auto found = input::sourceFrom(source).value_or(input::Source::NONE);
        ASSERT_NE(found, input::Source::NONE) << "there is no \"" << source << "\"";
        input({.type = type, .source = found});
    }
    static void input(input::Event event) { Input::i().push(std::move(event)); }

  private:
    static void draw() {
        threads::setCurrent(ThreadRole::RENDER, "main");
        Renderer::i().draw(now_ + FRAME);  // Just before the next step, so the picture shows the last one.
        threads::setCurrent(ThreadRole::MAIN, "main");
    }

  private:
    static inline std::unique_ptr<Engine> engine_;
    static inline GameClock::Clock::time_point now_{1s};
};
