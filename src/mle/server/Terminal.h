#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "mle/utils/Utils.h"

#ifdef _WIN32
#include <atomic>
#include <mutex>
#include <thread>
#endif

namespace mle {
/// What somebody types into the terminal in which this program runs, or another program writes into its standard input. One object at a time.
class Terminal final {
  public:
    MLE_NO_COPY_MOVE(Terminal)

    Terminal();
    ~Terminal();

    /// The lines that are complete since the last call. Never waits.
    [[nodiscard]] std::vector<std::string> lines();

  private:
    /// More without a line end is no command.
    static constexpr usize LONGEST = 65'536;

    /// Takes the lines out of `text`.
    [[nodiscard]] static std::vector<std::string> takeLines(std::string& text);
    /// Adds what has come. False at the end of the input.
    [[nodiscard]] bool read();

    std::string text_;
#ifdef _WIN32
    // There, nothing says whether reading would wait. So a thread waits.
    std::mutex mutex_;
    std::atomic<bool> ends_ = false;
    std::atomic<bool> has_ended_ = false;
    std::thread thread_;
#else
    bool is_open_ = true;
#endif
};
}  // namespace mle
