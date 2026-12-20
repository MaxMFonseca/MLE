#pragma once

#include <string>
#include <vector>

namespace mle::cook {
/// Looks at all texts in the Lua files of the service Files that look like the name of a file: "ui/heart.png", "enemies/Pack1.glb#Walk". Returns
/// a message for each one that leads to nothing, with its file and line, and with what somebody may have meant. A name that a script puts
/// together from several texts is left out. It needs the service Jobs too.
[[nodiscard]] std::vector<std::string> findWrongNames();
}  // namespace mle::cook
