#include "Logger.h"

#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/ringbuffer_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#include <fstream>

#include "CVar.h"

#ifdef _WIN32
#include "mle/utils/Windows.h"
#endif

namespace mle {
namespace {
constexpr usize KEPT_LOGS = 5;
constexpr usize RECENT_LINES = 512;

spdlog::level::level_enum toSpdlog(LogLevel level) {
    return as<spdlog::level::level_enum>(std::to_underlying(level));
}

/// latest.log becomes 1.log, 1.log becomes 2.log, and the oldest one goes.
void rotateLogs(const Path& dir) {
    const auto name = [&dir](usize i) { return i == 0 ? dir / "latest.log" : dir / fmt::format("{}.log", i); };
    std::error_code ec;
    for (usize i = KEPT_LOGS - 1; i > 0; --i) {
        if (std::filesystem::exists(name(i - 1), ec)) {
            std::filesystem::rename(name(i - 1), name(i), ec);
        }
    }
}
}  // namespace

namespace detail {
bool LogLimiter::pass(std::chrono::nanoseconds period) {
    const i64 now = std::chrono::steady_clock::now().time_since_epoch().count();
    i64 next = next_ns_.load(std::memory_order_relaxed);
    return now >= next && next_ns_.compare_exchange_strong(next, now + period.count(), std::memory_order_relaxed);
}
}  // namespace detail

struct LoggerData {
    std::shared_ptr<spdlog::sinks::sink> file;
    std::shared_ptr<spdlog::sinks::sink> terminal;
    std::shared_ptr<spdlog::sinks::ringbuffer_sink_mt> recent;
    std::shared_ptr<spdlog::logger> before;

    CVar<LogLevel> file_level{"log.level.file", MAX_LOG_LEVEL, "Smallest level in the log file: trace, debug, info, warn, error, critical, off"};
    CVar<LogLevel> terminal_level{"log.level.stdout", DEFAULT_LOG_LEVEL_STDOUT, "Smallest level printed to the terminal, same names"};
};

void Logger::init(const Path& dir) {
    data_ = std::make_shared<LoggerData>();
    rotateLogs(dir);
#ifdef _WIN32
    // The manifest does not reach the terminal, which still has a code page of its own.
    SetConsoleOutputCP(CP_UTF8);
#endif

    std::vector<spdlog::sink_ptr> sinks;

    data_->terminal = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
    data_->terminal->set_pattern("[%^%L%$][%T.%e][%s:%#][%t] %v");
    sinks.push_back(data_->terminal);

    data_->recent = std::make_shared<spdlog::sinks::ringbuffer_sink_mt>(RECENT_LINES);
    // These lines go into the crash report. That is a text file, so Windows adds the \r there.
    data_->recent->set_formatter(std::make_unique<spdlog::pattern_formatter>("[%L][%T.%e] %v", spdlog::pattern_time_type::local, "\n"));
    sinks.push_back(data_->recent);

    // spdlog cannot report a failed open without exceptions, so try it first. Both only append: on Windows the file
    // is still there when another running game has it open.
    const auto file_path = dir / "latest.log";
    const bool file_ok = std::ofstream{file_path, std::ios::app}.is_open();
    if (file_ok) {
        data_->file = std::make_shared<spdlog::sinks::basic_file_sink_mt>(file_path.string());
        data_->file->set_pattern("[%L][%Y-%m-%d %T.%e][%@][%!][%t] %v");
        sinks.push_back(data_->file);
    }

    const auto apply_levels = [data = data_.get()] {
        data->terminal->set_level(toSpdlog(data->terminal_level.get()));
        if (data->file) {
            data->file->set_level(toSpdlog(data->file_level.get()));
        }
    };
    apply_levels();
    data_->file_level.onChange(apply_levels);
    data_->terminal_level.onChange(apply_levels);

    const auto logger = std::make_shared<spdlog::logger>("MLE", sinks.begin(), sinks.end());
    logger->set_level(toSpdlog(MAX_LOG_LEVEL));
    // The file is complete however the program dies: a crash, the task manager, a cut report.
    logger->flush_on(spdlog::level::info);

    data_->before = spdlog::default_logger();
    spdlog::set_default_logger(logger);

    if (file_ok) {
        MLE_I("Log file: {}", file_path);
    } else {
        MLE_E("Cannot write {}. This run has no log file.", file_path);
    }
}

void Logger::shutdown() {
    flush();
    spdlog::set_default_logger(data_->before);
    spdlog::drop("MLE");  // spdlog has a list of all loggers. This one would stay there, with its file open.
    data_.reset();
}

void Logger::flush() {
    spdlog::default_logger_raw()->flush();
}

std::vector<std::string> Logger::recentLines(usize count) const {
    return data_->recent->last_formatted(count);
}
}  // namespace mle
