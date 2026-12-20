#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mle::cook {
/// there is no clip "Wlk", did you mean "Walk"? There are: Run, Walk
std::string thereIsNo(std::string_view what, std::string_view name, const std::vector<std::string>& options);
}  // namespace mle::cook
