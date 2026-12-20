#include "Host.h"

#include <algorithm>
#include <utility>

#include "mle/core/Logger.h"

namespace arena {
namespace {
/// All that a session needs to begin again
struct Start {
    u64 seed = 0;
    NetContent files{};
    void fields(this auto& self, auto& archive) { archive(self.seed, self.files); }
};
}  // namespace

Host::Host(CI ci) :
    files_(ci.net.content),
    net_(std::move(ci.net)),
    session_(std::move(ci.content), ci.seed) {
    if (!ci.record.empty()) {
        if (auto writer_r = SessionWriter::open(ci.record, toBytes(Start{.seed = ci.seed, .files = files_}))) {
            writer_ = std::move(*writer_r);
        }
    }
}

void Host::step(NetTime now) {
    const auto events = net_.update(now);
    if (writer_) {
        writer_->step(events);
    }
    session_.step(events);
    shake_ = std::max(shake_, session_.fight().shake());
    std::ranges::for_each(session_.guests(), [this](const Session::Guest& guest) { tell(guest); });
    if (session_.steps() % 2 == 0) {
        shake_ = 0.0F;
    }
    net_.flush(now);
}

void Host::tell(const Session::Guest& guest) {
    if (session_.steps() % 2 != 0 && !guest.is_near) {
        return;  // The others are shown a moment later, so the steps between are not missing.
    }
    const Fight& fight = session_.fight();
    const auto own = std::ranges::find(fight.players(), guest.player, &Player::id);
    if (own == fight.players().end()) {
        return;
    }
    const auto send = [&](const FromServer& message) { net_.send(guest.peer, toBytes(message), NetSend::LOOSE); };
    send(OwnState{.step = session_.steps(),
                  .order = guest.orders.last(),
                  .player = *own,
                  .wave = fight.wave(),
                  .left = fight.left(),
                  .kills = fight.kills(),
                  .lost = fight.lost(),
                  .shake = guest.is_near ? fight.shake() : shake_});
    Others others{.step = session_.steps()};
    const auto add = [&](const Fighter& who, u8 color) {
        if (who.id == guest.player) {
            return;
        }
        others.seen.push_back(see(who, fight.rules(), color));
        if (others.seen.size() == Others::MOST) {
            send(std::exchange(others, {.step = session_.steps()}));
        }
    };
    std::ranges::for_each(fight.players(), [&](const Player& who) { add(who, who.number); });
    std::ranges::for_each(fight.enemies(), [&](const Enemy& who) { add(who, 0); });
    send(others);
}

bool Host::replay(const Path& file, const Content& content, const NetContent& files) {
    auto reader_r = SessionReader::open(file);
    const auto start = reader_r ? fromBytes<Start>(reader_r->start()) : std::nullopt;
    if (!start) {
        return false;
    }
    for (const auto& difference : files.differences(start->files)) {
        MLE_W("It may end in another way, because the files are not those of this session: {}", difference);
    }
    Session session{content, start->seed};
    while (const auto events = reader_r->step()) {
        session.step(*events);
    }
    const Fight& fight = session.fight();
    MLE_I("After {} steps there are {} players in wave {}, and {} enemies are dead", session.steps(), fight.players().size(), fight.wave(), fight.kills());
    return true;
}
}  // namespace arena
