#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "Result.h"
#include "mle/utils/String.h"
#include "mle/utils/Utils.h"

namespace mle {
/// The words after a command. "Two words" in quotes are one argument.
class ConArgs final {
  public:
    explicit ConArgs(std::string_view text);

    [[nodiscard]] usize size() const { return args_.size(); }
    [[nodiscard]] bool empty() const { return args_.empty(); }
    /// Everything after the command, as it was typed.
    [[nodiscard]] const std::string& text() const { return text_; }

    /// Argument i, or an empty text when there are fewer.
    [[nodiscard]] std::string_view str(usize i) const { return i < args_.size() ? std::string_view{args_[i]} : std::string_view{}; }

    /// Argument i as a number: args.get<f32>(0).value_or(1.0F)
    template <typename T>
    [[nodiscard]] Expected<T> get(usize i) const {
        return i < args_.size() ? strTo<T>(args_[i]) : std::unexpected(Result::NOT_FOUND);
    }

  private:
    std::string text_;
    std::vector<std::string> args_;
};

/// A command for the terminal and the command line. It exists as long as the object does and runs on the main thread.
///
/// ConCmd stop_{"game.stop", "Ends the game", [this](const ConArgs&) { requestStop(); }};
class ConCmd final {
  public:
    MLE_NO_COPY_MOVE(ConCmd)

    using Callback = std::move_only_function<void(const ConArgs& args)>;

    ConCmd(std::string name, std::string description, Callback cb);
    ~ConCmd();

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] const std::string& description() const { return description_; }

  private:
    friend class Console;

    std::string name_;
    std::string description_;
    Callback cb_;
};
}  // namespace mle
