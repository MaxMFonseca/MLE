#include "Names.h"

#include <spdlog/fmt/ranges.h>

#include <ranges>

#include "mle/utils/String.h"

namespace mle::cook {
std::string thereIsNo(std::string_view what, std::string_view name, const std::vector<std::string>& options) {
    constexpr usize MAX_LISTED = 40;
    const auto start = fmt::format("there is no {} \"{}\"", what, name);
    if (options.empty()) {
        return fmt::format("{}, and no other one", start);
    }
    const auto match = closestMatch(name, options);
    return fmt::format("{}{} There are: {}{}", start, match.empty() ? "." : fmt::format(", did you mean \"{}\"?", match),
                       fmt::join(options | std::views::take(MAX_LISTED), ", "), options.size() > MAX_LISTED ? " and more" : "");
}
}  // namespace mle::cook
