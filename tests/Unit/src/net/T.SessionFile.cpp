#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

#include "Internet.h"
#include "TestUtils.h"
#include "mle/net/NetClient.h"
#include "mle/net/SessionFile.h"
#include "mle/utils/Hash.h"
#include "mle/utils/RNG.h"

namespace {
std::vector<NetEvent> eventsOf(u32 step) {
    std::vector<NetEvent> ret;
    ret.reserve(step % 3);
    for (usize i = 0; i < step % 3; ++i) {
        ret.push_back({.type = as<NetEvent::Type>(i), .peer = step, .bytes = Bytes(step), .text = std::string(i * 5, 'x')});
    }
    return ret;
}

/// A small game: each player has a place and a score, and its messages move it.
class SmallGame final {
  public:
    explicit SmallGame(u64 seed) :
        rng_(seed) {}

    void step(std::span<const NetEvent> events) {
        for (const NetEvent& event : events) {
            if (event.type == NetEvent::Type::JOINED) {
                players_[event.peer] = rng_.next();
            } else if (event.type == NetEvent::Type::LEFT) {
                players_.erase(event.peer);
            } else {
                players_[event.peer] += hash64(event.bytes, rng_.next());
            }
        }
    }
    [[nodiscard]] u64 state() const {
        Writer writer;
        writer(players_.size());
        std::ranges::for_each(players_, [&](const auto& one) { writer(one.first, one.second); });
        return hash64(writer.bytes());
    }

  private:
    RNG rng_;
    std::map<u32, u64> players_;
};
}  // namespace

TEST(SessionFile, GivesBackEveryStep) {
    const TempDir dir;
    {
        auto writer_r = SessionWriter::open(dir / "a.session", Bytes{1, 2, 3});
        ASSERT_TRUE(writer_r.has_value());
        for (u32 i = 0; i < 200; ++i) {
            writer_r->step(eventsOf(i));
        }
        // It is there already before the end, but for the last second.
        auto reader_r = SessionReader::open(dir / "a.session");
        ASSERT_TRUE(reader_r.has_value());
        u32 steps = 0;
        while (reader_r->step()) {
            ++steps;
        }
        EXPECT_GE(steps, 180);
    }
    auto reader_r = SessionReader::open(dir / "a.session");
    ASSERT_TRUE(reader_r.has_value());
    EXPECT_EQ(reader_r->start(), (Bytes{1, 2, 3}));
    for (u32 i = 0; i < 200; ++i) {
        const auto events = reader_r->step();
        ASSERT_TRUE(events.has_value());
        ASSERT_TRUE(std::ranges::equal(*events, eventsOf(i))) << i;
    }
    EXPECT_FALSE(reader_r->step().has_value());
    EXPECT_FALSE(reader_r->step().has_value());
}

TEST(SessionFile, ADamagedOneGivesWhatIsBefore) {
    const TempDir dir;
    std::vector<usize> ends;  // Of each step
    {
        auto writer_r = SessionWriter::open(dir / "a.session", Bytes{1, 2, 3});
        ASSERT_TRUE(writer_r.has_value());
        for (u32 i = 0; i < 12; ++i) {
            writer_r->step(eventsOf(i));
            std::fflush(writer_r->file_.get());
            ends.push_back(std::filesystem::file_size(dir / "a.session"));
        }
    }
    const auto bytes = readFileBytes(dir / "a.session").value_or(Bytes{});
    ASSERT_EQ(bytes.size(), ends.back());
    RNG rng{3};
    for (usize size = 0; size < bytes.size(); ++size) {
        std::ofstream{dir / "b.session", std::ios::binary}.write(rAs<const char*>(bytes.data()), as<std::streamsize>(size));
        auto reader_r = SessionReader::open(dir / "b.session");
        ASSERT_EQ(reader_r.has_value(), size >= 8 + 4 + 4 + 3) << size;
        i64 steps = 0;
        while (reader_r.has_value() && reader_r->step()) {
            ++steps;
        }
        ASSERT_EQ(steps, std::ranges::count_if(ends, [&](usize end) { return end <= size; })) << size;

        auto wrong = bytes;  // And wrong bytes break nothing.
        wrong[size] = as<u8>(rng.next());
        std::ofstream{dir / "c.session", std::ios::binary}.write(rAs<const char*>(wrong.data()), as<std::streamsize>(wrong.size()));
        auto wrong_r = SessionReader::open(dir / "c.session");
        while (wrong_r.has_value() && wrong_r->step()) {
        }
    }
}

TEST(SessionFile, SaysWhyItDoesNotOpen) {
    const TempDir dir;
    std::ignore = SessionWriter::open(dir / "a.session", Bytes{1, 2, 3});
    const auto whole_r = readFileBytes(dir / "a.session");
    ASSERT_TRUE(whole_r.has_value());
    const auto open = [&](usize changed) {
        Bytes bytes = *whole_r;
        bytes.at(changed) ^= 0x40U;
        std::ofstream{dir / "b.session", std::ios::binary}.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
        return SessionReader::open(dir / "b.session").error_or(Result::OK);
    };
    // Four bytes with a size are first.
    EXPECT_EQ(open(4), Result::PARSE_ERROR);
    EXPECT_EQ(open(8), Result::VERSION_MISMATCH);
    EXPECT_EQ(SessionReader::open(dir / "a.session").error_or(Result::OK), Result::OK);
}

TEST(SessionFile, ZerosAreNoSteps) {
    const TempDir dir;
    {
        auto writer_r = SessionWriter::open(dir / "a.session", {});
        ASSERT_TRUE(writer_r.has_value());
        writer_r->step(eventsOf(2));
    }
    std::filesystem::resize_file(dir / "a.session", 5000);  // A file system after a power cut
    auto reader_r = SessionReader::open(dir / "a.session");
    ASSERT_TRUE(reader_r.has_value());
    EXPECT_TRUE(reader_r->step().has_value());
    EXPECT_FALSE(reader_r->step().has_value());
}

#ifdef __linux__
TEST(SessionFile, AFullDiskEndsItOnce) {
    auto writer_r = SessionWriter::open("/dev/full", {});
    EXPECT_FALSE(writer_r.has_value());
    SessionWriter writer{FileHnd{std::fopen("/dev/full", "wb")}};
    for (u32 i = 0; i < 200; ++i) {
        writer.step(eventsOf(i));
    }
    EXPECT_EQ(writer.file_, nullptr);
}
#endif

TEST(SessionFile, ReplaysAWholeSession) {
    const TempDir dir;
    constexpr NetAddress SERVER{.port = 1};
    const BadLine::CI bad{.loss = 0.1F, .delay = 0.03F, .jitter = 0.03F};
    Internet net;
    NetTime now{1h};
    std::vector<u64> states;
    {
        NetServer::CI ci;
        ci.lines.push_back(net.line(SERVER, bad));
        NetServer server{std::move(ci)};
        std::vector<std::unique_ptr<NetClient>> clients;
        SmallGame game{77};
        auto writer_r = SessionWriter::open(dir / "a.session", toBytes(u64{77}));
        ASSERT_TRUE(writer_r.has_value());
        for (int i = 0; i < 1200; ++i) {
            if (i % 200 == 0) {
                const NetAddress me{.ip = {as<u8>(i / 100)}, .port = 5};
                clients.push_back(std::make_unique<NetClient>(NetClient::CI{.line = net.line(me, bad), .server = SERVER}));
            }
            if (i == 900) {
                clients.erase(clients.begin());
            }
            now += 16'667us;
            const auto events = server.update(now);
            writer_r->step(events);
            game.step(events);
            states.push_back(game.state());
            server.flush(now);
            for (const auto& client : clients) {
                (void)client->update(now);
                client->send(toBytes(i), i % 7 == 0 ? NetSend::SURE : NetSend::LOOSE);
                client->flush(now);
            }
        }
    }
    auto reader_r = SessionReader::open(dir / "a.session");
    ASSERT_TRUE(reader_r.has_value());
    SmallGame again{fromBytes<u64>(reader_r->start()).value_or(0)};
    for (usize i = 0; i < states.size(); ++i) {
        const auto events = reader_r->step();
        ASSERT_TRUE(events.has_value());
        again.step(*events);
        ASSERT_EQ(again.state(), states[i]) << "step " << i;
    }
    EXPECT_NE(states[1000], states[1001]);
}
