#include <filesystem>
#include <memory>
#include <string>

#include "EngineTest.h"
#include "World.h"
#include "mle/client/Client.h"
#include "mle/input/Input.h"
#include "mle/utils/File.h"

using input::EventType;

namespace {
/// Counts jumps, in C++ and in Lua.
class JumpingLayer final : public Layer {
  public:
    explicit JumpingLayer(int& jumps) :
        jumps_(jumps) {}

    Result start() override {
        context_ = Input::i().pushContext("test");
        return Result::OK;
    }

    void simulate(const Step& /*step*/) override {
        if (Input::i().action("test.jump").pressed()) {
            ++jumps_;
            const auto pressed_r = Client::i().lua().run("return C.input.pressed('test.jump')");
            EXPECT_TRUE(pressed_r.has_value() && pressed_r->as<bool>());
        }
    }

  private:
    int& jumps_;
    input::ContextHnd context_;
};

class LiveInput : public EngineTest {
  protected:
    static void save(std::string_view code) {
        const auto path = testDir() / "game/keys/test.lua";
        std::filesystem::create_directories(path.parent_path());
        ASSERT_EQ(writeFileAtomic(path, code), Result::OK);
        World::look();
        World::look();
        frames(1);
    }
    static void tap(std::string_view key) {
        input(EventType::PRESS, key);
        input(EventType::RELEASE, key);
        frames(1);
    }
};
}  // namespace

TEST_F(LiveInput, AScriptAndTheGameHearOfAPressAlsoWithNewKeys) {
    save("return { test = { jump = 'j' } }");
    ASSERT_EQ(Input::i().load("keys/test"), Result::OK);
    int jumps = 0;
    open(std::make_unique<JumpingLayer>(jumps));
    tap("j");
    EXPECT_EQ(jumps, 1);
    tap("space");
    EXPECT_EQ(jumps, 1);

    // Not only another letter: a file with the same size and time looks like the one before.
    save("return { test = { jump = 'space' } }");
    tap("j");
    EXPECT_EQ(jumps, 1);
    tap("space");
    EXPECT_EQ(jumps, 2);
    for (const auto& error : Client::i().lua().errors()) {
        EXPECT_FALSE(error.starts_with("keys/test.lua")) << error;
    }
}
