#pragma once

#include <memory>
#include <thread>

#include "EngineTest.h"

/// A test with the engine as players have it: a window, a sound card, a render thread and real time. One engine is there for all tests of a suite.
class WindowTest : public ::testing::Test {
  protected:
    static void SetUpTestSuite() {
        engine_ = std::make_unique<Engine>(coreCI());
        ASSERT_TRUE(engine_->running()) << engine_->error();
    }
    static void TearDownTestSuite() {
        engine_.reset();
        failForMessages();
    }

    void TearDown() override {
        closeLayers();
        failForMessages();
    }

    /// Every layer of the test is gone after this. A test needs it when they use its own variables in draw(), stop() or the destructor, or draw a GamePass
    /// that belongs to the test.
    static void closeLayers() {
        Client::i().open(std::make_unique<Layer>());
        auto& layers = Client::i().layers_;
        for (layers.change(0); layers.loading() != nullptr; layers.change(Renderer::i().current())) {
            Jobs::i().runLane(JobLane::MAIN);
            std::this_thread::yield();
        }
        while (!layers.cancelled_.empty() || !layers.gone_.empty()) {
            Client::i().turn(Client::Clock::now());
            std::this_thread::yield();
        }
    }

  private:
    static inline std::unique_ptr<Engine> engine_;
};
