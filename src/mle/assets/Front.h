#pragma once

#include <atomic>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mle/cook/File.h"
#include "mle/core/Files.h"

namespace mle::assets {
/// What a file says about everything in it, without the data. Any thread.
struct Front {
    std::string name;                              ///< "goblins/Pack1.glb"
    Files::File source{};                          ///< The one that counts for this name
    Path own{};                                    ///< When cookOwn() has cooked it: where that is. Empty when it is only in `bytes`
    Bytes bytes{};                                 ///< The whole file when it is a small one, or nothing
    cook::File file{};                             ///< Its facts
    std::string error{};                           ///< Why there are no facts
    bool is_raw = false;                           ///< It has to be cooked first, and says nothing yet.
    std::vector<std::string> asked{};              ///< Without facts: the files that were read to make some, or were missing
    mutable std::atomic<bool> is_checked = false;  ///< Somebody has looked whether it is old.

    /// What is there at once. It may be older than its source.
    [[nodiscard]] static std::shared_ptr<Front> read(const std::string& name);

    /// "mods/bob_frost/goblins/Pack1.glb", for mistakes that have nothing to do with the cooked file
    [[nodiscard]] std::string_view sourceLabel() const;
    [[nodiscard]] const cook::Part* find(std::string_view part, cook::Kind kind) const { return error.empty() ? file.find(part, kind) : nullptr; }
    /// Why there is no such part, or nothing
    [[nodiscard]] std::string mistakeIn(std::string_view part, cook::Kind kind) const;
    /// The data of a part, which is certain to fit to its facts.
    [[nodiscard]] std::expected<Bytes, std::string> readData(const cook::Part& part) const;

    /// One of these files is a reason to look at it again.
    [[nodiscard]] bool comesFrom(std::span<const std::string> files) const;
    /// Whether the same things are in both
    [[nodiscard]] bool isLike(const Front& other) const;

    /// Takes over the facts. False when something is wrong with the file.
    bool take(OpenFile& cooked);
};
using FrontHnd = std::shared_ptr<const Front>;
}  // namespace mle::assets
