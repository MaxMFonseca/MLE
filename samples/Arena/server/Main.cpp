#include <memory>

#include "Host.h"
#include "mle/core/CVar.h"
#include "mle/net/UdpLine.h"
#include "mle/server/Server.h"

namespace arena {
namespace {
/// The fight on a computer without a screen. ArenaServer --port 7777 --record fight.session, and later ArenaServer --replay fight.session
class ArenaServer final : public ServerGame {
  public:
    Result start() override {
        auto content = Content::read(Server::i().lua());
        if (!content) {
            return Result::LUA_ERROR;
        }
        if (!replay_.get().empty()) {
            Server::i().requestStop();
            return Host::replay(replay_.get(), *content, NetContent::ofThisGame()) ? Result::OK : Result::PARSE_ERROR;
        }
        auto line_r = UdpLine::open(as<u16>(port_.get()));
        if (!line_r) {
            return line_r.error();
        }
        Host::CI ci{.content = std::move(*content), .net = {.content = NetContent::ofThisGame()}, .seed = RNG{}.next(), .record = record_.get()};
        ci.net.lines.push_back(std::move(*line_r));
        host_ = std::make_unique<Host>(std::move(ci));
        return Result::OK;
    }
    void step(const Step& /*step*/) override { host_->step(std::chrono::steady_clock::now()); }
    void stop() override { host_.reset(); }

  private:
    CVar<u32> port_{"port", PORT, "Players join here, with UDP", {.max = 65'535}};
    CVar<std::string> record_{"record", "", "Writes everything that players do into this file"};
    CVar<std::string> replay_{"replay", "", "Plays such a file again, as fast as it can, and says how it ends"};
    std::unique_ptr<Host> host_;
};
}  // namespace
}  // namespace arena

int main(int argc, char** argv) {
    return mle::runServer({.argc = argc, .argv = argv, .org = "MLE", .name = "ArenaServer"}, [] { return std::make_unique<arena::ArenaServer>(); });
}
