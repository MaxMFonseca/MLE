#include "NetServer.h"

#include <algorithm>
#include <utility>

#include "BadLine.h"
#include "Handshake.h"
#include "mle/core/Logger.h"

namespace mle {
namespace {
using net::Handshake;
using net::MessageKind;

constexpr i64 MAX_STRANGERS = 64;  // That have not joined, or were refused a moment ago
constexpr i64 MAX_STRANGERS_IN_ONE_PLACE = 8;
constexpr usize MAX_JOIN = 65'536;           // Bytes that somebody can say before we know them
constexpr usize MAX_WAITING = 32'000'000;    // Bytes for somebody who does not take them
constexpr usize PACKETS_IN_ONE_GO = 10'000;  // So nobody can keep us from the rest of the step
constexpr auto SILENT = 3s;                  // Then somebody else may have the place.
}  // namespace

NetServer::NetServer(CI ci) :
    content_(std::move(ci.content)),
    max_peers_(ci.max_peers),
    proof_(std::make_unique<net::AddressProof>()) {
    std::ranges::transform(ci.lines, std::back_inserter(lines_), [](auto& line) { return BadLine::bySettings(std::move(line)); });
}

NetServer::~NetServer() {
    for (auto& [token, peer] : peers_) {
        if (peer.state != Peer::State::GONE) {
            leave(peer, "The server has ended", true);
        }
    }
}

std::span<const NetEvent> NetServer::update(NetTime now) {
    setNow(now);
    events_ = std::exchange(later_, {});
    hears_ = true;  // Later, the game goes through the events while it calls kick().
    NetAddress from;
    Bytes packet;
    for (usize i = 0; i < lines_.size(); ++i) {
        lines_[i]->update(now);
        for (usize count = 0; count < PACKETS_IN_ONE_GO && lines_[i]->receive(from, packet); ++count) {
            receive(i, from, packet);
        }
    }
    checkPeers();
    hears_ = false;
    return events_;
}

void NetServer::setNow(NetTime now) {
    if (now - now_ > net::PAUSE) {
        awake_ = now;
    }
    now_ = now;
}

void NetServer::receive(usize line, const NetAddress& from, std::span<const u8> packet) {
    Reader reader{packet};
    u64 token = 0;
    reader(token);
    if (token == 0) {
        greet(line, from, packet);
        return;
    }
    const auto found = peers_.find(token);
    if (found == peers_.end() || !found->second.connection.receive(packet, now_)) {
        return;
    }
    Peer& peer = found->second;
    peer.talks = true;
    if ((peer.address != from || peer.line != line) && peer.state == Peer::State::JOINED && now_ - peer.last_question >= 100ms) {
        // Some routers give a player another address in the middle of a game. But maybe somebody wants us to send everything to a stranger.
        peer.last_question = now_;
        answer(line, from, {.kind = Handshake::Kind::CHALLENGE, .client = peer.client, .value = proof_->of(from, peer.client, now_)});
    }
    while (const auto message = peer.connection.next()) {
        hear(peer, *message);
    }
}

void NetServer::checkPeers() {
    for (auto& [token, peer] : peers_) {
        if (peer.state == Peer::State::GONE) {
            continue;
        }
        if (silenceOf(peer) > net::TIMEOUT) {
            leave(peer, "The connection was lost", false);
        } else if (peer.state == Peer::State::JOINING && now_ - std::max(peer.since, awake_) > net::TIMEOUT) {
            leave(peer, "Joining has taken too long", true);
        } else if (peer.connection.broken()) {
            leave(peer, "The connection is broken", true);
        } else if (peer.connection.waiting() > MAX_WAITING) {
            leave(peer, "The connection is too slow", true);
        }
    }
    std::erase_if(peers_, [&](const auto& one) { return one.second.state == Peer::State::GONE && now_ - one.second.since > net::TIMEOUT; });
}

NetTime::duration NetServer::silenceOf(const Peer& peer) const {
    return now_ - std::max(peer.connection.heard(), awake_);
}

void NetServer::greet(usize line, const NetAddress& from, std::span<const u8> packet) {
    const auto hello = fromBytes<Handshake>(packet);
    if (!hello || hello->kind != Handshake::Kind::HELLO || packet.size() < net::HELLO_SIZE) {
        return;
    }
    if (hello->protocol != net::PROTOCOL) {
        answer(line, from, {.kind = Handshake::Kind::REFUSED, .client = hello->client, .text = "This server needs another version of the game"});
        return;
    }
    if (!proof_->isRight(hello->value, from, hello->client, now_)) {
        answer(line, from, {.kind = Handshake::Kind::CHALLENGE, .client = hello->client, .value = proof_->of(from, hello->client, now_)});
        return;
    }
    if (const auto known = std::ranges::find_if(peers_, [&](const auto& one) { return one.second.client == hello->client; }); known != peers_.end()) {
        known->second.line = line;  // It has another address, or our answer got lost.
        known->second.address = from;
        answer(line, from, {.kind = Handshake::Kind::ACCEPTED, .client = hello->client, .value = known->first});
        return;
    }
    if (!hasRoomFor(line, from, hello->client)) {
        return;
    }
    const u64 token = net::secret();
    const auto place =
        peers_.try_emplace(token, Peer{.line = line, .address = from, .client = hello->client, .connection = Connection{token, now_}, .since = now_}).first;
    place->second.connection.limit(MAX_JOIN);
    answer(line, from, {.kind = Handshake::Kind::ACCEPTED, .client = hello->client, .value = token});
}

bool NetServer::hasRoomFor(usize line, const NetAddress& from, u64 client) {
    // Those who wait here cost us memory, and one computer must not take all the places.
    const auto is_stranger = [](const auto& one) { return one.second.number == 0; };
    const auto is_near = [&](const auto& one) { return is_stranger(one) && one.second.address.isNear(from); };
    if (std::ranges::count_if(peers_, is_stranger) >= MAX_STRANGERS) {
        // Somebody may have many addresses. So the oldest one goes, and who really wants to join is there only for a moment.
        const auto age = [&](const auto& one) { return is_stranger(one) ? one.second.since : NetTime::max(); };
        peers_.erase(std::ranges::min_element(peers_, {}, age));
    }
    if (std::ranges::count_if(peers_, is_near) >= MAX_STRANGERS_IN_ONE_PLACE) {
        answer(line, from, {.kind = Handshake::Kind::REFUSED, .client = client, .text = "Too many try to join this server. Try it again in a moment"});
        return false;
    }
    return true;
}

void NetServer::answer(usize line, const NetAddress& to, const Handshake& what) {
    lines_[line]->send(to, toBytes(what));
}

void NetServer::hear(Peer& peer, const Bytes& message) {
    if (peer.state == Peer::State::GONE || message.empty()) {
        return;
    }
    const auto content = std::span{message}.subspan(1);
    switch (as<MessageKind>(message[0])) {
        case MessageKind::JOIN:
            if (peer.state == Peer::State::JOINING) {
                join(peer, content);
            }
            break;
        case MessageKind::GAME:
            if (peer.state == Peer::State::JOINED) {
                events_.push_back({.type = NetEvent::Type::MESSAGE, .peer = peer.number, .bytes = {content.begin(), content.end()}});
            }
            break;
        case MessageKind::GOODBYE:
            leave(peer, "The player has left", false);
            break;
        case MessageKind::WELCOME:
            break;
    }
}

void NetServer::join(Peer& peer, std::span<const u8> content) {
    Reader reader{content};
    NetContent theirs;
    Bytes about;
    reader(theirs, about);
    if (!reader.done()) {
        leave(peer, "The server does not understand this game", true);
        return;
    }
    if (const auto differences = theirs.differences(content_); !differences.empty()) {
        std::string text = "This game is not the same as that of the server:";
        for (const auto& difference : differences) {
            text += "\n" + difference;
        }
        leave(peer, text, true);
        return;
    }
    if (peers() >= max_peers_) {
        // Maybe one of them is the same player, whose connection was lost a moment ago.
        const auto silent =
            std::ranges::find_if(peers_, [&](const auto& one) { return one.second.state == Peer::State::JOINED && silenceOf(one.second) > SILENT; });
        if (silent == peers_.end()) {
            leave(peer, "The game is full", true);
            return;
        }
        leave(silent->second, "The connection was lost", true);
    }
    peer.state = Peer::State::JOINED;
    peer.number = ++last_number_;
    peer.connection.limit(Connection::MAX_SURE);
    peer.connection.send(net::makeMessage(MessageKind::WELCOME, std::span<const u8>{}), NetSend::SURE);
    MLE_I("Player {} has joined from {}", peer.number, peer.address);
    events_.push_back({.type = NetEvent::Type::JOINED, .peer = peer.number, .bytes = std::move(about)});
}

void NetServer::leave(Peer& peer, const std::string& reason, bool say_goodbye) {
    if (peer.state == Peer::State::JOINED) {
        MLE_I("Player {} is gone: {}", peer.number, reason);
        (hears_ ? events_ : later_).push_back({.type = NetEvent::Type::LEFT, .peer = peer.number, .text = reason});
    }
    peer.state = Peer::State::GONE;
    peer.since = now_;
    peer.reason = reason;
    peer.talks = false;
    if (say_goodbye) {
        sayGoodbye(peer);
    }
}

void NetServer::sayGoodbye(Peer& peer) {
    peer.last_goodbye = now_;
    for (int i = 0; i < net::GOODBYES; ++i) {
        peer.connection.send(net::makeMessage(MessageKind::GOODBYE, std::string_view{peer.reason}.substr(0, net::MAX_TEXT)), NetSend::LOOSE);
        sendOut(peer);
    }
}

void NetServer::send(u32 peer, std::span<const u8> message, NetSend how) {
    if (Peer* const to = find(peer)) {
        to->connection.send(net::makeMessage(MessageKind::GAME, message), how);
    }
}

void NetServer::kick(u32 peer, const std::string& reason) {
    if (Peer* const who = find(peer)) {
        leave(*who, reason, true);
    }
}

void NetServer::flush(NetTime now) {
    setNow(now);
    for (auto& [token, peer] : peers_) {
        if (peer.state != Peer::State::GONE) {
            sendOut(peer);
        } else if (std::exchange(peer.talks, false) && now - peer.last_goodbye > 100ms) {
            sayGoodbye(peer);
        }
    }
}

void NetServer::sendOut(Peer& peer) {
    peer.connection.flush(now_, [&](std::span<const u8> packet) { lines_[peer.line]->send(peer.address, packet); });
}

NetServer::Peer* NetServer::find(u32 number) {
    return const_cast<Peer*>(std::as_const(*this).find(number));
}

const NetServer::Peer* NetServer::find(u32 number) const {
    const auto found = std::ranges::find_if(peers_, [&](const auto& one) { return one.second.state == Peer::State::JOINED && one.second.number == number; });
    return found == peers_.end() ? nullptr : &found->second;
}

f32 NetServer::ping(u32 peer) const {
    const Peer* const found = find(peer);
    return found != nullptr ? found->connection.ping() : 0.0F;
}

usize NetServer::peers() const {
    return as<usize>(std::ranges::count_if(peers_, [](const auto& one) { return one.second.state == Peer::State::JOINED; }));
}
}  // namespace mle
