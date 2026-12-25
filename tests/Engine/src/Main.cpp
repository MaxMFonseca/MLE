#include <memory>

#include "TestUtils.h"
#include "mle/Engine.h"

namespace {
/// Every message of the Vulkan validation layer is a failure.
void failForMessages() {
    for (const auto& message : takeValidationMessages()) {
        ADD_FAILURE() << "Message of the validation layer: " << message.id << "\n" << message.text;
    }
}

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
    void TearDown() override {
        engine_.reset();
        failForMessages();
    }

  private:
    Core::CI ci_;
    std::unique_ptr<Engine> engine_;
};

class Gate : public ::testing::EmptyTestEventListener {
    void OnTestEnd(const ::testing::TestInfo& /*info*/) override { failForMessages(); }
};
}  // namespace

// Graphics drivers and the libraries of the desktop never free all of their memory, and a report about them helps nobody.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "detect_leaks=0";
}
// lavapipe destroys a fence while another one of its threads still signals it.
extern "C" const char* __tsan_default_suppressions() {  // NOLINT(bugprone-reserved-identifier, readability-identifier-naming)
    return "race:pthread_mutex_destroy\nrace:pthread_cond_destroy\n";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    // gtest deletes both.
    ::testing::AddGlobalTestEnvironment(new EngineEnvironment(argc, argv));
    ::testing::UnitTest::GetInstance()->listeners().Append(new Gate());
    return RUN_ALL_TESTS();
}
