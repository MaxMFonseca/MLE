#include "NetClient.h"

#include <algorithm>
#include <utility>

#include "BadLine.h"
#include "Handshake.h"
#include "mle/core/Logger.h"

namespace mle {
namespace {
using net::Handshake;
using net::MessageKind;

constexpr auto NO_ANSWER = 5s;
constexpr auto HELLO_AGAIN = 250ms;
}  // namespace

NetClient::NetClient(CI ci) :
    line_(BadLine::bySettings(std::move(ci.line))),
    server_(ci.server),
    number_(net::secret()) {
    Writer writer;
    writer(ci.content, ci.about);
    join_ = net::makeMessage(MessageKind::JOIN, writer.bytes());
}

NetClient::~NetClient() {
    leave();
}

std::span<const Bytes> NetClient::update(NetTime now) {
    setNow(now);
    messages_.clear();
    line_->update(now);
    // From whatever address: a server may have several. Nobody else knows our number or the token.
    NetAddress from;
    Bytes packet;
    while (state_ != State::GONE && line_->receive(from, packet)) {
        Reader reader{packet};
        u64 token = 0;
        reader(token);
        if (token == 0) {
            hearServer(packet);
        } else if (connection_ && connection_->receive(packet, now)) {
            while (const auto message = connection_->next()) {
                hear(*message);
            }
        }
    }
    if (state_ == State::GONE) {
        return messages_;
    }
    if (!connection_) {
        if (now - awake_ > NO_ANSWER) {
            end(fmt::format("Nobody answers at {}", server_), false);
        }
    } else if (connection_->broken() || now - std::max(connection_->heard(), awake_) > net::TIMEOUT) {
        end("The connection to the server was lost", false);
    }
    return messages_;
}

void NetClient::setNow(NetTime now) {
    if (now - now_ > net::PAUSE) {
        awake_ = now;
    }
    now_ = now;
}

void NetClient::hearServer(std::span<const u8> packet) {
    const auto answer = fromBytes<Handshake>(packet);
    if (!answer || answer->client != number_) {
        return;
    }
    switch (answer->kind) {
        case Handshake::Kind::CHALLENGE:
            proof_ = answer->value;
            has_to_answer_ = true;
            break;
        case Handshake::Kind::ACCEPTED:
            if (!connection_) {
                connection_.emplace(answer->value, now_);
                connection_->send(join_, NetSend::SURE);
            }
            break;
        case Handshake::Kind::REFUSED:
            if (!connection_) {
                end(answer->text, false);
            }
            break;
        case Handshake::Kind::HELLO:
            break;
    }
}

void NetClient::hear(const Bytes& message) {
    if (message.empty() || state_ == State::GONE) {
        return;
    }
    switch (as<MessageKind>(message[0])) {
        case MessageKind::WELCOME:
            state_ = State::JOINED;
            break;
        case MessageKind::GAME:
            // A LOOSE one can be faster than the WELCOME.
            if (state_ == State::JOINED) {
                messages_.emplace_back(message.begin() + 1, message.end());
            }
            break;
        case MessageKind::GOODBYE:
            end({message.begin() + 1, message.end()}, false);
            break;
        case MessageKind::JOIN:
            break;
    }
}

void NetClient::send(std::span<const u8> message, NetSend how) {
    if (state_ == State::JOINED && connection_) {
        connection_->send(net::makeMessage(MessageKind::GAME, message), how);
    }
}

void NetClient::flush(NetTime now) {
    setNow(now);
    if (state_ == State::GONE) {
        return;
    }
    sendOut();
    if (std::exchange(has_to_answer_, false) || (!connection_ && now - last_hello_ >= HELLO_AGAIN)) {
        last_hello_ = now;
        sayHello();
    }
}

void NetClient::sayHello() {
    Handshake hello{.kind = Handshake::Kind::HELLO, .client = number_, .value = proof_};
    hello.text.resize(net::HELLO_SIZE - toBytes(hello).size());
    line_->send(server_, toBytes(hello));
}

void NetClient::sendOut() {
    if (connection_) {
        connection_->flush(now_, [&](std::span<const u8> packet) { line_->send(server_, packet); });
    }
}

void NetClient::end(std::string reason, bool say_goodbye) {
    if (state_ == State::GONE) {
        return;
    }
    for (int i = 0; i < net::GOODBYES && connection_ && say_goodbye; ++i) {
        connection_->send(net::makeMessage(MessageKind::GOODBYE, std::string_view{}), NetSend::LOOSE);
        sendOut();
    }
    state_ = State::GONE;
    reason_ = std::move(reason);
    MLE_I("The connection to {} has ended: {}", server_, reason_);
}
}  // namespace mle
