#pragma once

#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "Service.h"
#include "mle/utils/Types.h"

namespace mle {
/// Writes crash/<time>.txt in the user folder when the program dies: reason, call stack and the last log lines.
/// Windows also gets a minidump next to it, which Visual Studio opens.
class CrashHandler final {
    MLE_SERVICE(CrashHandler)

  public:
    void init(const Path& dir, std::string_view program);
    void shutdown();

    /// Adds a line to a later report, for example the name of the graphics card.
    void setInfo(std::string_view name, std::string value);

  private:
    std::mutex mutex_;
    std::vector<std::pair<std::string, std::string>> info_;
};
}  // namespace mle
