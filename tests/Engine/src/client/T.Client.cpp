#include <atomic>
#include <memory>

#include "TestUtils.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"

namespace {
struct Seen {
    std::atomic<int> updates = 0;
    std::atomic<int> renders = 0;
    std::atomic<bool> running = false;
    bool rendered_after_shutdown = false;
};

/// Stops the game itself, once it was updated and drawn.
class StoppingLayer final : public client::Layer {
  public:
    explicit StoppingLayer(Seen& seen) :
        seen_(seen) {}

    void init() override { seen_.running = true; }
    void shutdown() override { seen_.running = false; }

    void update(const client::UpdateTiming& /*timing*/) override {
        if (++seen_.updates >= 5 && seen_.renders >= 2) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
        }
    }
    void renderTo(ImageRef /*target*/, const client::RenderTiming& /*timing*/) override { draw(); }
    ImageRef render(const client::RenderTiming& /*timing*/) override {
        draw();
        return nullptr;
    }

  private:
    void draw() {
        ++seen_.renders;
        seen_.rendered_after_shutdown |= !seen_.running;
    }

    Seen& seen_;
};
}  // namespace

// CTest runs this one alone, because it stops the renderer, and three times, so the engine starts three times too.
TEST(Client, RunsAGameUntilItStops) {
    Seen seen;
    Client::i().pushGameLayer(std::make_unique<StoppingLayer>(seen));
    Client::i().run();
    EXPECT_GE(seen.updates, 5);
    EXPECT_GE(seen.renders, 2);
    EXPECT_FALSE(seen.running);
    EXPECT_FALSE(seen.rendered_after_shutdown);
}
