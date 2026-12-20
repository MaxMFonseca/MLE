#pragma once

#include <optional>

#include "Session.h"
#include "mle/net/NetServer.h"
#include "mle/net/SessionFile.h"

namespace arena {
/// The server of a fight. It is in the game of the one who plays alone or lets others join, or in ArenaServer.
class Host final {
  public:
    struct CI {
        Content content{};
        NetServer::CI net{};
        u64 seed = 0;
        Path record{};  ///< Writes the session into this file.
    };
    explicit Host(CI ci);

    void step(NetTime now);

    [[nodiscard]] const Session& session() const { return session_; }

    /// Plays a file again, for whoever looks for a mistake. False when it cannot be read.
    static bool replay(const Path& file, const Content& content, const NetContent& files);

  private:
    void tell(const Session::Guest& guest);

  private:
    const NetContent files_;
    NetServer net_;
    Session session_;
    std::optional<SessionWriter> writer_;
    f32 shake_ = 0.0F;  // The most since the last message to those who are far away
};
}  // namespace arena
