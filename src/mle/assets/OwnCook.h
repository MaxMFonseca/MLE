#pragma once

#include <memory>
#include <optional>
#include <string>

#include "Front.h"
#include "mle/core/Files.h"

// Cooks what no build has cooked: the files of a mod, and those that somebody changes while the game runs. All of this belongs into a job.
namespace mle::assets {
/// A file and what a tool has made of it, both from the highest layer that has one of them. In a release there is only the cooked form, in a mod
/// often only the source.
struct Forms {
    std::optional<Files::File> cooked{};
    std::optional<Files::File> source{};
};
[[nodiscard]] Forms formsOf(const std::string& name);

/// Whether the cooker would make something else of the source now. When there is no source, nothing is old. Without `exact`, a cooked file that
/// is newer than all its sources is believed, and none of them has to be read.
[[nodiscard]] bool isOld(const Front& front, bool exact);

/// Cooks the source of this name, or takes what an earlier start has cooked from the same content: it is kept in the folder of the player. When
/// something is wrong, the error of the result says what.
[[nodiscard]] std::shared_ptr<Front> cookOwn(const std::string& name);
}  // namespace mle::assets
