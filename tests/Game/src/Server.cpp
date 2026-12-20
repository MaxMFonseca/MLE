#include "mle/server/Server.h"

#include <chrono>

#include "mle/core/Logger.h"

using namespace mle;

namespace {
/// The rules of the game of this test: it says what it has, and counts.
class CountingGame final : public ServerGame {
  public:
    Result start() override {
        const auto damage_r = Server::i().lua().run("return require('data').weapon.bow.damage");
        if (!damage_r.has_value()) {
            return damage_r.error();
        }
        MLE_I("It has started with bow {}", *damage_r);
        return Result::OK;
    }
    void step(const Step& step) override {
        start_ = steps_ == 0 ? std::chrono::steady_clock::now() : start_;
        steps_ = step.number;
    }
    void stop() override {
        const std::chrono::duration<f32> time = std::chrono::steady_clock::now() - start_;
        MLE_I("It has saved. Speed: {:.0f}", as<f32>(steps_ - 1) / time.count());
    }

  private:
    u64 steps_ = 0;
    std::chrono::steady_clock::time_point start_;
};
}  // namespace

int main(int argc, char** argv) {
    return runServer({.argc = argc, .argv = argv, .name = "GameServer", .version = "1.4"}, [] { return std::make_unique<CountingGame>(); });
}
