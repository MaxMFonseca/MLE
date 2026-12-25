#include <SDL3/SDL_scancode.h>

#include <filesystem>
#include <memory>
#include <string>
#include <tuple>

#include "TestUtils.h"
#include "World.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/input/Input.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"

using input::EventType;
using input::Source;

namespace {
/// Presses J until it is a jump. Then the file says Space, and it goes on with that.
class PlayedLayer final : public client::Layer {
  public:
    explicit PlayedLayer(std::string& jumps) :
        jumps_(jumps) {}

    void init() override {
        std::filesystem::create_directories(file_.parent_path());
        EXPECT_EQ(writeFileAtomic(file_, "return { test = { jump = 'j' } }"), Result::OK);
        std::ignore = World::takeChanged();
        EXPECT_EQ(Input::i().load("keys/test"), Result::OK);
        context_ = Input::i().pushContext("test");
    }

    // The file stays, because Input wants it until the end of the program.
    void shutdown() override {
        for (const auto& error : Client::i().lua().errors()) {
            EXPECT_FALSE(error.starts_with("keys/test.lua")) << error;
        }
    }

    void update(const client::UpdateTiming& /*timing*/) override {
        if (jumps_ == "j space " || watch_.elapsedSec() > 20.0F) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
            return;  // On a slow machine more updates follow before the end.
        }
        if (Input::i().action("test.jump").pressed()) {
            const auto pressed_r = Client::i().lua().run("C.input.pressed('test.jump')");
            EXPECT_TRUE(pressed_r.has_value() && pressed_r->as<bool>());
            if (jumps_.empty()) {
                // Not only one letter: a file with the same size and time looks like the one before.
                EXPECT_EQ(writeFileAtomic(file_, "return { test = { jump = 'space' } }"), Result::OK);
            }
            jumps_ += input::name(key_) + " ";
            key_ = as<Source>(SDL_SCANCODE_SPACE);
        }
        for (const auto type : {EventType::PRESS, EventType::RELEASE}) {
            Input::i().push({.type = type, .source = key_});
        }
    }

  private:
    std::string& jumps_;  // The names of the keys
    Path file_ = testDir() / "game/keys/test.lua";
    input::ContextHnd context_;
    Source key_ = as<Source>(SDL_SCANCODE_J);
    Stopwatch watch_;
};
}  // namespace

TEST(Input, AScriptAndTheGameHearOfAPressAlsoWithNewKeys) {
    std::string jumps;
    Client::i().pushGameLayer(std::make_unique<PlayedLayer>(jumps));
    Client::i().run();
    EXPECT_EQ(jumps, "j space ");
}
