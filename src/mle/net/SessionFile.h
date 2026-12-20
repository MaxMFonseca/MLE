#pragma once

#include <optional>
#include <span>
#include <vector>

#include "NetServer.h"
#include "mle/utils/File.h"

namespace mle {
/// Writes down a whole session: how it has started, and everything that came from outside, step by step. The same rules with the same content make the
/// same game of it again, to look for a mistake or to look at a fight. Written while it runs, so after a crash only the last second is missing.
///
/// Everything else in the steps has to be the same each time: random numbers with a seed from the start, Lua::setSeed(), no time of the clock, no order of
/// pairs() or of addresses in memory, and no weak tables of Lua. Commands from the terminal and files that change while it runs are not in it. Other processors
/// and builds may round differently.
class SessionWriter final {
  public:
    /// `start` is all that the game needs to begin again, like a save, the seed and the NetContent.
    [[nodiscard]] static Expected<SessionWriter> open(const Path& path, std::span<const u8> start);

    /// In every step, also when nothing has come.
    void step(std::span<const NetEvent> events);

  private:
    explicit SessionWriter(FileHnd file) :
        file_(std::move(file)) {}
    void write(std::span<const u8> bytes);
    void giveUp();

    FileHnd file_;  // Empty after a mistake. Then the game goes on without it.
    u64 steps_ = 0;
};

class SessionReader final {
  public:
    [[nodiscard]] static Expected<SessionReader> open(const Path& path);

    [[nodiscard]] const Bytes& start() const { return start_; }
    /// What came in the next step. Nothing at the end, also when the file ends in the middle of a step. Good until the next call.
    [[nodiscard]] std::optional<std::span<const NetEvent>> step();

  private:
    SessionReader() = default;

    Bytes file_;
    usize place_ = 0;
    Bytes start_;
    std::vector<NetEvent> events_;
};
}  // namespace mle
