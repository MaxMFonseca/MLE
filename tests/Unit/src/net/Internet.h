#pragma once

#include <deque>
#include <map>
#include <memory>
#include <utility>

#include "mle/net/BadLine.h"

namespace mle {
/// A network in which everybody has an address and can also lie about it
struct Internet {
    std::map<NetAddress, std::deque<std::pair<NetAddress, Bytes>>> arrived{};
    std::map<NetAddress, usize> bytes{};  // To each address
    bool is_out = false;                  // Nothing arrives.

    class Line final : public NetLine {
      public:
        Line(Internet& net, const NetAddress& me) :
            net_(net),
            me_(me) {}
        void send(const NetAddress& to, std::span<const u8> packet) override {
            if (!net_.is_out) {
                net_.arrived[to].emplace_back(me_, Bytes{packet.begin(), packet.end()});
                net_.bytes[to] += packet.size();
            }
        }
        bool receive(NetAddress& from, Bytes& packet) override {
            auto& mine = net_.arrived[me_];
            if (mine.empty()) {
                return false;
            }
            std::tie(from, packet) = std::move(mine.front());
            mine.pop_front();
            return true;
        }

      private:
        Internet& net_;
        const NetAddress me_;
    };

    [[nodiscard]] std::unique_ptr<NetLine> line(const NetAddress& me, BadLine::CI bad = {}) {
        bad.seed += me.port;
        return std::make_unique<BadLine>(std::make_unique<Line>(*this, me), bad);
    }
};
}  // namespace mle
