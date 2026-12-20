#pragma once

#include <span>
#include <string>
#include <string_view>

namespace mle {
class Lua;
}  // namespace mle

namespace mle::audio {
/// Tells whoever calls with a name that does not exist. It is only logged once until something is loaded again, with the line of the script if
/// one has called.
struct Report {
    Lua* lua = nullptr;  ///< May be missing.

    /// there is no event "ui.selct", did you mean "ui.select"?
    void unknown(std::string_view what, std::string_view name, std::span<const std::string> names) const;
};
}  // namespace mle::audio
