#pragma once

#include <string>

#include "File.h"

namespace mle::cook {
/// A text for people: a line for the file, and one for each part with its facts
[[nodiscard]] std::string describe(const File& file);
}  // namespace mle::cook
