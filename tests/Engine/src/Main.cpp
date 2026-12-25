#include <memory>

#include "TestUtils.h"
#include "mle/Engine.h"

namespace {
// Started once for all tests: creating a window and a Vulkan device per test would take minutes.
// --gtest_repeat=2 --gtest_recreate_environments_when_repeating stops it and starts it again in between.
class EngineEnvironment : public ::testing::Environment {
  public:
    EngineEnvironment(int argc, char** argv) :
        ci_{.argc = argc, .argv = argv, .name = "EngineTests", .version = "1.4", .layers = {{.name = "game", .path = testDir() / "game", .watched = true}}} {}

    void SetUp() override {
        std::filesystem::create_directories(testDir() / "game");
        engine_ = std::make_unique<Engine>(ci_);
        ASSERT_TRUE(engine_->running()) << Engine::error();
    }
    void TearDown() override { engine_.reset(); }

  private:
    Core::CI ci_;
    std::unique_ptr<Engine> engine_;
};
}  // namespace

// Graphics drivers and the libraries of the desktop never free all of their memory, and a report about them helps nobody.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "detect_leaks=0";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    ::testing::AddGlobalTestEnvironment(new EngineEnvironment(argc, argv));  // gtest deletes it
    return RUN_ALL_TESTS();
}
