#pragma once

#include <span>
#include <string>
#include <vector>

#include "mle/utils/Types.h"

namespace mle {
/// The rules that a game runs with: which version, which mods, and what their Lua files say. Pictures and models do not count.
struct NetContent {
    struct Part {
        std::string name{};     ///< "game" or "mods/bob_frost"
        std::string version{};  ///< "1.2"
        u64 hash = 0;           ///< Of its files

        void fields(this auto& self, auto& archive) { archive(self.name, self.version, self.hash); }
        bool operator==(const Part&) const = default;
    };
    std::vector<Part> parts{};  ///< The lowest layer comes first.

    /// Of this program. Only Lua files in these folders count, or all when there are none here. So a mod that changes nothing but a menu may be different.
    /// Reads them all, so do it once for each session.
    [[nodiscard]] static NetContent ofThisGame(std::span<const std::string> folders = {});

    /// What a player has to change to play with this server, one sentence for each. Nothing when both are the same.
    [[nodiscard]] std::vector<std::string> differences(const NetContent& server) const;

    void fields(this auto& self, auto& archive) { archive(self.parts); }
};
}  // namespace mle
