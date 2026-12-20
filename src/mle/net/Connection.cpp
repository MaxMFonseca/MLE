#include "Connection.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

#include "mle/core/Logger.h"
#include "mle/utils/Archive.h"

namespace mle {
namespace {
// A packet: token, number, what has arrived, and then chunks until its end.
enum class Chunk : u8 {
    PING,   // Nothing but the wish for an answer
    LOOSE,  // u16 size, bytes
    PIECE,  // u16 number, u16 size, bytes
    LAST,   // The same, and the message ends here.
};
constexpr usize PIECE_SIZE = 1024;
constexpr usize ANSWER_SIZE = 1 + 2 + 32;
constexpr usize HEADER = 8 + 2 + ANSWER_SIZE;
constexpr usize PIECE_HEADER = 1 + 2 + 2;
static_assert(HEADER + PIECE_HEADER + PIECE_SIZE <= NetLine::MAX_PACKET);
static_assert(HEADER + 3 + Connection::MAX_LOOSE <= NetLine::MAX_PACKET);

constexpr usize MAX_BURST = 64;  // Pieces in one flush, or the buffers on the way overflow.
constexpr f32 MIN_WINDOW = 16.0F;
constexpr f32 SHRINK = 0.7F;
constexpr f32 FIRST_PATIENCE = 1.0F;  // Seconds, more than the ping to the other side of the world
constexpr f32 MIN_PATIENCE = 0.15F;   // The other side may have a hitch.
constexpr f32 MAX_PATIENCE = 2.0F;
constexpr auto QUIET = 100ms;  // Longer than that, nobody is silent.
constexpr f32 LOSS_MEMORY = 0.02F;

f32 secondsBetween(NetTime from, NetTime to) {
    return std::chrono::duration<f32>(to - from).count();
}
/// How far b is after a, also when the numbers have started again from 0 in between
int distance(u16 a, u16 b) {
    return as<i16>(as<u16>(b - a));
}
void append(Bytes& to, std::span<const u8> bytes) {
    to.insert(to.end(), bytes.begin(), bytes.end());
}
}  // namespace

struct Connection::Received {
    struct Part {
        Chunk kind{};
        u16 number = 0;
        std::span<const u8> bytes;
    };
    u16 number = 0;
    bool answers = false;
    u16 newest = 0;
    std::span<const u8> before_newest;
    std::vector<Part> parts;
};

Connection::Connection(u64 token, NetTime now) :
    token_(token),
    heard_(now) {
}

void Connection::send(std::span<const u8> message, NetSend how) {
    if (how == NetSend::LOOSE) {
        if (message.size() > MAX_LOOSE) {
            MLE_E("A LOOSE message has {} bytes, but only {} are possible. It is lost. Send several short ones", message.size(), MAX_LOOSE);
            return;
        }
        loose_.emplace_back(message.begin(), message.end());
        return;
    }
    MLE_CHECK(message.size() <= MAX_SURE, "a message with {} bytes is too long, at most {}", message.size(), MAX_SURE);
    waiting_ += message.size();
    do {  // Also once for an empty one
        const auto part = message.first(std::min(message.size(), PIECE_SIZE));
        message = message.subspan(part.size());
        ++waiting_;
        pieces_.push_back({.bytes = {part.begin(), part.end()}, .is_last = message.empty()});
    } while (!message.empty());
}

bool Connection::parse(std::span<const u8> packet, Received& into) const {
    Reader reader{packet};
    u64 token = 0;
    u8 answer = 0;
    reader(token, into.number, answer);
    if (!reader.ok() || token != token_ || answer > HISTORY / 8 + 1 || packet.size() > NetLine::MAX_PACKET) {
        return false;
    }
    if (answer > 0) {
        into.answers = true;
        reader(into.newest);
        const usize size = answer - 1U;
        if (!reader.ok() || reader.rest().size() < size || distance(into.newest, next_packet_) <= 0 || distance(into.newest, next_packet_) > 0x4000) {
            return false;
        }
        into.before_newest = reader.rest().first(size);
        reader = Reader{reader.rest().subspan(size)};
    }
    while (reader.ok() && !reader.rest().empty()) {
        Received::Part part;
        reader(atMost(part.kind, Chunk::LAST));
        if (part.kind == Chunk::PIECE || part.kind == Chunk::LAST) {
            reader(part.number);
        }
        if (part.kind != Chunk::PING) {
            u16 size = 0;
            reader(size);
            if (!reader.ok() || size > reader.rest().size() || (part.kind == Chunk::PIECE && size != PIECE_SIZE) ||
                (part.kind == Chunk::LAST && size > PIECE_SIZE)) {
                return false;
            }
            part.bytes = reader.rest().first(size);
            reader = Reader{reader.rest().subspan(size)};
        }
        into.parts.push_back(part);
    }
    return reader.ok();
}

bool Connection::receive(std::span<const u8> bytes, NetTime now) {
    Received packet;
    if (broken_ || !parse(bytes, packet)) {
        return false;
    }
    const int ahead = has_heard_ ? distance(newest_, packet.number) : 1;
    if (ahead > 0) {
        before_newest_ = has_heard_ && as<usize>(ahead) <= HISTORY ? (before_newest_ << as<usize>(ahead)) : std::bitset<HISTORY>{};
        if (has_heard_ && as<usize>(ahead) <= HISTORY) {
            before_newest_.set(as<usize>(ahead) - 1);
        }
        newest_ = packet.number;
        has_heard_ = true;
    } else if (ahead == 0 || as<usize>(-ahead) > HISTORY || before_newest_.test(as<usize>(-ahead) - 1)) {
        return false;  // Here already, or so old that nobody knows
    } else {
        before_newest_.set(as<usize>(-ahead) - 1);
    }
    heard_ = std::max(heard_, now);
    ++heard_since_[0];
    owes_answer_ = owes_answer_ || !packet.parts.empty();
    hearOf(packet, now);
    for (const auto& part : packet.parts) {
        if (part.kind == Chunk::LOOSE) {
            messages_.emplace_back(part.bytes.begin(), part.bytes.end());
        } else if (part.kind != Chunk::PING) {
            add(part.number, part.kind == Chunk::LAST, part.bytes);
        }
    }
    return true;
}

void Connection::hearOf(const Received& packet, NetTime now) {
    if (!packet.answers) {
        return;
    }
    for (Sent& sent : sent_) {
        const int behind = distance(sent.number, packet.newest);
        const auto bit = as<usize>(behind - 1);
        if (!sent.arrived &&
            (behind == 0 || (behind > 0 && bit < packet.before_newest.size() * 8 && std::bitset<8>{packet.before_newest[bit / 8]}.test(bit % 8)))) {
            hasArrived(sent, now);
        }
    }
    while (!pieces_.empty() && pieces_.front().arrived) {
        pieces_.pop_front();
        ++first_piece_;
    }
    forgetSent(now);
}

void Connection::hasArrived(Sent& sent, NetTime now) {
    sent.arrived = true;
    if (sent.asks) {
        const f32 took = secondsBetween(sent.at, now);
        swing_ = has_ping_ ? std::lerp(swing_, std::abs(took - ping_), 0.25F) : took / 2.0F;
        ping_ = has_ping_ ? std::lerp(ping_, took, 0.125F) : took;
        has_ping_ = true;
    }
    for (const u16 number : sent.pieces) {
        const int place = distance(first_piece_, number);
        if (place < 0 || as<usize>(place) >= pieces_.size() || pieces_[as<usize>(place)].arrived) {
            continue;
        }
        Piece& piece = pieces_[as<usize>(place)];
        on_their_way_ -= piece.on_its_way ? 1 : 0;
        waiting_ -= piece.bytes.size() + 1;
        piece.arrived = true;
        window_ = std::min(window_ + (window_ < calm_ ? 1.0F : 1.0F / window_), as<f32>(WINDOW));
    }
}

f32 Connection::patience() const {
    return has_ping_ ? std::clamp(ping_ + (4.0F * swing_) + 0.02F, MIN_PATIENCE, MAX_PATIENCE) : FIRST_PATIENCE;
}

void Connection::findLost(NetTime now) {
    const f32 longest = patience();
    for (Sent& sent : sent_) {
        if (secondsBetween(sent.at, now) <= longest) {
            break;
        }
        if (!sent.arrived && !sent.lost) {
            isLost(sent, now);
        }
    }
    forgetSent(now);
}

void Connection::forgetSent(NetTime now) {
    // An answer that comes after all still says how long the way is, and that the packet was not lost.
    while (!sent_.empty() && (sent_.front().arrived || secondsBetween(sent_.front().at, now) > 2.0F * MAX_PATIENCE)) {
        if (sent_.front().asks) {
            loss_ = std::lerp(loss_, sent_.front().arrived ? 0.0F : 1.0F, LOSS_MEMORY);
        }
        sent_.pop_front();
    }
}

void Connection::isLost(Sent& sent, NetTime now) {
    sent.lost = true;
    for (const u16 number : sent.pieces) {
        const int place = distance(first_piece_, number);
        if (place >= 0 && as<usize>(place) < pieces_.size() && std::exchange(pieces_[as<usize>(place)].on_its_way, false)) {
            on_their_way_ -= pieces_[as<usize>(place)].arrived ? 0 : 1;
        }
    }
    if (!sent.pieces.empty() && sent.at > shrunk_) {  // Once for all that were on their way together
        shrunk_ = now;
        window_ = calm_ = std::max(window_ * SHRINK, MIN_WINDOW);
    }
}

void Connection::add(u16 number, bool is_last, std::span<const u8> bytes) {
    const int ahead = distance(next_piece_, number);
    if (ahead < 0 || as<usize>(ahead) >= WINDOW) {
        return;  // Here already. A side that keeps to the rules never sends one that is too far ahead.
    }
    early_.try_emplace(number, Piece{.bytes = {bytes.begin(), bytes.end()}, .is_last = is_last});
    for (auto next = early_.find(next_piece_); next != early_.end(); next = early_.find(next_piece_)) {
        append(unfinished_, next->second.bytes);
        if (unfinished_.size() > most_) {
            broken_ = true;
            unfinished_ = Bytes{};  // {} would keep the memory.
            early_.clear();
            return;
        }
        if (next->second.is_last) {
            messages_.push_back(std::exchange(unfinished_, {}));
        }
        early_.erase(next);
        ++next_piece_;
    }
}

std::optional<Bytes> Connection::next() {
    if (messages_.empty()) {
        return std::nullopt;
    }
    std::optional<Bytes> ret{std::move(messages_.front())};
    messages_.pop_front();
    return ret;
}

Bytes Connection::makeAnswer() {
    // It speaks of all packets since the third last flush, so two answers may get lost.
    const usize speaks_of = std::clamp(std::reduce(heard_since_.begin(), heard_since_.end()) + 32, usize{32}, HISTORY);
    std::shift_right(heard_since_.begin(), heard_since_.end(), 1);
    heard_since_[0] = 0;
    if (!has_heard_) {
        return {0};
    }
    std::array<u8, HISTORY / 8> history{};
    for (usize i = 0; i < speaks_of; ++i) {
        history[i / 8] |= as<u8>(before_newest_.test(i) ? 1U << (i % 8) : 0U);
    }
    const auto used = std::span{history}.first((speaks_of + 7) / 8);
    Writer writer;
    writer(as<u8>(1 + used.size()), newest_);
    std::ranges::for_each(used, [&](u8 byte) { writer(byte); });
    return writer.take();
}

void Connection::flush(NetTime now, const std::function<void(std::span<const u8>)>& out) {
    findLost(now);

    const Bytes answer = makeAnswer();
    usize place = 0;  // In pieces_
    usize burst = 0;
    const auto next_piece = [&]() -> Piece* {
        const usize end = std::min(pieces_.size(), WINDOW);
        while (place < end && (pieces_[place].on_its_way || pieces_[place].arrived)) {
            ++place;
        }
        return place < end && burst < MAX_BURST && as<f32>(on_their_way_) < window_ ? &pieces_[place] : nullptr;
    };

    bool is_first = true;
    while (true) {
        Writer writer;
        writer(token_, next_packet_);
        Bytes packet = writer.take();
        append(packet, answer);
        Sent sent{.number = next_packet_, .at = now};
        const auto put = [&](Chunk kind, std::optional<u16> number, std::span<const u8> bytes) {
            Writer head;
            head(kind);
            if (number) {
                head(*number);
            }
            head(as<u16>(bytes.size()));
            append(packet, head.bytes());
            append(packet, bytes);
            sent.asks = true;
        };
        while (!loose_.empty() && packet.size() + 3 + loose_.front().size() <= NetLine::MAX_PACKET) {
            put(Chunk::LOOSE, std::nullopt, loose_.front());
            loose_.pop_front();
        }
        for (Piece* piece = next_piece(); piece != nullptr; piece = next_piece()) {
            if (packet.size() + PIECE_HEADER + piece->bytes.size() > NetLine::MAX_PACKET) {
                break;
            }
            const auto number = as<u16>(first_piece_ + place);
            put(piece->is_last ? Chunk::LAST : Chunk::PIECE, number, piece->bytes);
            sent.pieces.push_back(number);
            piece->on_its_way = true;
            ++on_their_way_;
            ++burst;
        }
        if (!sent.asks) {
            const bool is_quiet = now - last_question_ >= QUIET;
            if (!is_first || (!is_quiet && !owes_answer_)) {
                break;
            }
            if (is_quiet) {
                append(packet, Bytes{std::to_underlying(Chunk::PING)});
                sent.asks = true;
            }
        }
        out(packet);
        ++next_packet_;
        last_question_ = sent.asks ? now : last_question_;
        sent_.push_back(std::move(sent));
        owes_answer_ = false;
        is_first = false;
    }
}
}  // namespace mle
