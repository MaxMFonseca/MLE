#include "BadLine.h"

#include <algorithm>
#include <utility>

#include "mle/core/CVar.h"

namespace mle {
namespace {
constexpr f32 LONGEST_QUEUE = 0.2F;

CVar<f32> loss_setting_{"net.loss", 0.0F, "The part of all packets that gets lost, to try a game with a bad connection", {.min = 0.0F, .max = 1.0F}};
CVar<f32> delay_setting_{"net.delay", 0.0F, "Seconds that each packet takes longer. Counts from the next connection on", {.min = 0.0F, .max = 2.0F}};
CVar<f32> jitter_setting_{"net.jitter", 0.0F, "Up to so many more seconds for some of them", {.min = 0.0F, .max = 1.0F}};

NetTime::duration seconds(f32 value) {
    return std::chrono::duration_cast<NetTime::duration>(std::chrono::duration<f32>(value));
}
}  // namespace

BadLine::BadLine(std::unique_ptr<NetLine> line, const CI& ci) :
    line_(std::move(line)),
    ci_(ci),
    rng_(ci.seed) {
}

std::unique_ptr<NetLine> BadLine::bySettings(std::unique_ptr<NetLine> line) {
    const CI ci{.loss = loss_setting_.get(), .delay = delay_setting_.get(), .jitter = jitter_setting_.get(), .seed = RNG{}.next()};
    return ci.loss > 0.0F || ci.delay > 0.0F || ci.jitter > 0.0F ? std::make_unique<BadLine>(std::move(line), ci) : std::move(line);
}

void BadLine::send(const NetAddress& to, std::span<const u8> packet) {
    NetTime start = now_;
    if (ci_.rate > 0.0F) {
        start = std::max(free_, now_);
        if (start - now_ > seconds(LONGEST_QUEUE)) {
            return;
        }
        start = free_ = start + seconds(as<f32>(packet.size()) / ci_.rate);
    }
    if (rng_.maybe(ci_.loss)) {
        return;
    }
    for (int times = rng_.maybe(ci_.twice) ? 2 : 1; times > 0; --times) {
        const NetTime arrives = start + seconds(ci_.delay + (ci_.jitter * rng_.rngf()));
        if (arrives <= now_) {
            line_->send(to, packet);
            continue;
        }
        on_its_way_.emplace(arrives, Packet{.to = to, .bytes = {packet.begin(), packet.end()}});
    }
}

void BadLine::update(NetTime now) {
    now_ = now;
    line_->update(now);
    const auto end = on_its_way_.upper_bound(now);
    std::for_each(on_its_way_.begin(), end, [&](const auto& one) { line_->send(one.second.to, one.second.bytes); });
    on_its_way_.erase(on_its_way_.begin(), end);
}
}  // namespace mle
