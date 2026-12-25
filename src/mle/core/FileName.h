#pragma once

#include <string>
#include <string_view>

namespace mle {
/// The name of a file in the data of a game, maybe with a part of it: "weapons/1-9.glb#cinder_bow". Reading one from Lua fails when
/// there is no such file.
struct FileName {
    std::string text;

    [[nodiscard]] std::string_view file() const { return std::string_view{text}.substr(0, text.find('#')); }
    /// "cinder_bow", or nothing. What it means is up to the one who loads the file.
    [[nodiscard]] std::string_view part() const { return text.contains('#') ? std::string_view{text}.substr(text.find('#') + 1) : ""; }

    bool operator==(const FileName&) const = default;
};
}  // namespace mle
