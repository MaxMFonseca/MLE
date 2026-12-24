#include <gtest/gtest.h>

#include "mle/client/Client.h"
#include "mle/core/Core.h"
#include "mle/renderer/Renderer.h"

namespace {
// Started once for all tests: creating a window and a Vulkan device per test would take minutes.
class EngineEnvironment : public ::testing::Environment {
  public:
    EngineEnvironment(int argc, char** argv) :
        argc_(argc),
        argv_(argv) {}

    void SetUp() override {
        mle::Core::InitInfo core_ii;
        core_ii.argc = argc_;
        core_ii.argv = argv_;

        mle::Core::i().init(core_ii);
        mle::Client::i().init();
        mle::Renderer::i().init();
    }

    void TearDown() override {
        mle::Renderer::i().stop();  // The render thread uses everything that shutdown() destroys.
        mle::Renderer::i().shutdown();
        mle::Core::i().shutdown();
    }

  private:
    int argc_;
    char** argv_;
};
}  // namespace

// The Lua state is never destroyed, and the leak check cannot look into LuaJIT's memory to see that it is still in use.
extern "C" const char* __asan_default_options() {  // NOLINT(bugprone-reserved-identifier)
    return "detect_leaks=0";
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    ::testing::AddGlobalTestEnvironment(new EngineEnvironment(argc, argv));
    return RUN_ALL_TESTS();
}
