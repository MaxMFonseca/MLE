#include "CrashHandler.h"

#include <array>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <stacktrace>
#include <utility>

#include "Logger.h"
#include "mle/utils/String.h"
// Needs Logger.h first.
#include <spdlog/details/os.h>

#ifdef _WIN32
#include "mle/utils/Windows.h"
// Needs windows.h first.
#include <dbghelp.h>
#else
#include <unistd.h>
#endif

namespace mle {
namespace {
#ifdef _WIN32
constexpr auto NO_FILE = "NUL";
#else
constexpr auto NO_FILE = "/dev/null";
#endif

// A stack overflow leaves no stack for the handler, so it has its own.
constexpr u32 CRASH_STACK_SIZE = 256 * 1024;

// The program is broken when this is used, and most often it is the memory. So the first part of a report allocates nothing.
struct CrashState {
    std::array<char, 4096> dir{};
    std::array<char, 4096> info{};
    std::FILE* file = nullptr;  // Points to NO_FILE until the crash.
    std::array<char, 4096> buffer{};
};
CrashState state_;
std::atomic_flag crashing_;
thread_local bool reporting_ = false;
thread_local std::array<char, 2048> reason_{};  // Each thread has its own, because several can fail at once.

template <usize N>
void copyText(std::array<char, N>& to, std::string_view text) {
    to.at(text.copy(to.data(), N - 1)) = '\0';
}

using FileName = std::array<char, 4200>;

/// crash/2026-01-31_17-05-09 without an ending
FileName reportName() {
    FileName ret{};
    std::array<char, 32> time{};
    const std::tm t = spdlog::details::os::localtime();  // std::localtime allocates.
    std::strftime(time.data(), time.size(), "%Y-%m-%d_%H-%M-%S", &t);
    std::snprintf(ret.data(), ret.size(), "%s/%s", state_.dir.data(), time.data());
    return ret;
}

FileName withEnding(FileName name, const char* ending) {
    std::strncat(name.data(), ending, name.size() - std::strlen(name.data()) - 1);
    return name;
}

/// What is most likely to work, and what matters most. It is on the disk before anything else is tried.
std::FILE* beginReport(const FileName& path, const char* what) {
    std::FILE* f = state_.file != nullptr ? std::freopen(path.data(), "w", state_.file) : nullptr;
    if (f != nullptr) {
        std::setvbuf(f, state_.buffer.data(), _IOFBF, state_.buffer.size());
    } else {
        f = stderr;
    }
    std::fprintf(f, "%s\n%s\n%s\n", what, reason_.data(), state_.info.data());
    if (std::fflush(f) == 0 && f != stderr) {
        std::fprintf(stderr, "Crash report: %s\n", path.data());
    }
    return f;
}

void finishReport(std::FILE* f) {
    constexpr usize MAX_FRAMES = 100;  // An endless recursion has thousands.
    std::fprintf(f, "Call stack:\n");
    int i = 0;
    for (const auto& entry : std::stacktrace::current(0, MAX_FRAMES)) {
        const auto file = entry.source_file();
        std::fprintf(f, "#%-2d %s\n      %s:%u\n", i++, entry.description().c_str(), file.empty() ? "?" : file.c_str(), entry.source_line());
    }
    std::fflush(f);

    if (Logger::running()) {
        std::fprintf(f, "\nLast log lines:\n");
        for (const auto& line : Logger::i().recentLines(100)) {
            std::fputs(line.c_str(), f);
        }
        std::fflush(f);
        Logger::i().flush();
    }
}

#ifdef _WIN32
void writeMinidump(const FileName& path, EXCEPTION_POINTERS* exception) {
    // Only the wide function takes more than 260 characters.
    std::array<wchar_t, std::tuple_size_v<FileName>> wide{};
    MultiByteToWideChar(CP_UTF8, 0, path.data(), -1, wide.data(), as<int>(wide.size()));
    HANDLE file = CreateFileW(wide.data(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    MINIDUMP_EXCEPTION_INFORMATION info{.ThreadId = GetCurrentThreadId(), .ExceptionPointers = exception, .ClientPointers = FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpWithIndirectlyReferencedMemory, &info, nullptr, nullptr);
    CloseHandle(file);
}

void report(const char* what, EXCEPTION_POINTERS* exception) {
    while (crashing_.test_and_set() && !reporting_) {
        Sleep(INFINITE);  // Another thread writes the report. It ends the program.
    }
    if (std::exchange(reporting_, true)) {
        return;  // The report itself crashed.
    }
    const auto name = reportName();
    auto* f = beginReport(withEnding(name, ".txt"), what);
    writeMinidump(withEnding(name, ".dmp"), exception);
    finishReport(f);
}

LONG WINAPI onException(EXCEPTION_POINTERS* exception) {
    std::array<char, 64> what{};
    std::snprintf(what.data(), what.size(), "Exception 0x%08lx", exception->ExceptionRecord->ExceptionCode);
    report(what.data(), exception);
    return EXCEPTION_EXECUTE_HANDLER;
}

void onAbort(int /*signal*/) {
    std::signal(SIGABRT, onAbort);  // Windows takes it away before the call, and then a second thread would end the program.
    // There is no exception, but without one the minidump does not know which thread it was.
    CONTEXT context{};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record{};
    record.ExceptionCode = STATUS_FATAL_APP_EXIT;
    EXCEPTION_POINTERS exception{.ExceptionRecord = &record, .ContextRecord = &context};
    report("Aborted", &exception);
}

LPTOP_LEVEL_EXCEPTION_FILTER old_filter_ = nullptr;

void install() {
    ULONG stack = CRASH_STACK_SIZE;
    SetThreadStackGuarantee(&stack);

    old_filter_ = SetUnhandledExceptionFilter(onException);
    std::signal(SIGABRT, onAbort);
}

void uninstall() {
    SetUnhandledExceptionFilter(old_filter_);
    std::signal(SIGABRT, SIG_DFL);
}
#else
constexpr std::array SIGNALS = {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL};
constexpr unsigned REPORT_TIMEOUT_S = 10;
std::array<struct sigaction, SIGNALS.size()> old_actions_{};
alignas(16) std::array<char, CRASH_STACK_SIZE> signal_stack_{};

const char* signalName(int signal) {
    switch (signal) {
        case SIGSEGV:
            return "Segmentation fault (SIGSEGV)";
        case SIGABRT:
            return "Aborted (SIGABRT)";
        case SIGBUS:
            return "Bus error (SIGBUS)";
        case SIGFPE:
            return "Arithmetic error (SIGFPE)";
        case SIGILL:
            return "Illegal instruction (SIGILL)";
        default:
            return "Unknown signal";
    }
}

void uninstall() {
    for (usize i = 0; i < SIGNALS.size(); ++i) {
        sigaction(SIGNALS.at(i), &old_actions_.at(i), nullptr);
    }
}

void onSignal(int signal) {
    while (crashing_.test_and_set() && !reporting_) {
        pause();  // Another thread writes the report. It ends the program.
    }
    if (!std::exchange(reporting_, true)) {
        // The report can hang, for example when the memory allocator is what broke. Then the alarm ends the program.
        std::signal(SIGALRM, SIG_DFL);
        alarm(REPORT_TIMEOUT_S);
        finishReport(beginReport(withEnding(reportName(), ".txt"), signalName(signal)));
    }
    uninstall();  // Now the system ends the program, also when the report itself crashed.
    std::raise(signal);
}

void install() {
    const stack_t stack{.ss_sp = signal_stack_.data(), .ss_flags = 0, .ss_size = signal_stack_.size()};
    sigaltstack(&stack, nullptr);

    struct sigaction action{};
    action.sa_handler = onSignal;
    action.sa_flags = SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (usize i = 0; i < SIGNALS.size(); ++i) {
        sigaction(SIGNALS.at(i), &action, &old_actions_.at(i));
    }
}
#endif

/// exit() stops no service. Their threads would go on while the statics disappear, and crash somewhere else.
void onExit() {
    if (CrashHandler::running()) {
        MLE_CRASH("exit() was called while the engine runs. Leave main() instead.");
    }
}
}  // namespace

void crash(const std::string& msg, const std::source_location& loc) {
    const auto text = fmt::format("{} [{}:{} {}]", msg, loc.file_name(), loc.line(), loc.function_name());
    copyText(reason_, text);
    if (Logger::running()) {
        MLE_C("{}", text);
    } else {
        std::fprintf(stderr, "%s\n", text.c_str());
    }
    std::abort();
}

void CrashHandler::init(const Path& dir, std::string_view program) {
    copyText(state_.dir, dir.string());
    state_.file = std::fopen(NO_FILE, "w");
    setInfo("Program", fmt::format("{} ({} build)", program, IS_DEBUG_BUILD ? "debug" : "release"));
    setInfo("Engine", ENGINE_VERSION);
    install();
    // What is older is destroyed later, and a report needs the log.
    (void)spdlog::default_logger_raw();
    [[maybe_unused]] static const int ONCE = std::atexit(onExit);
}

void CrashHandler::shutdown() {
    uninstall();
    if (state_.file != nullptr) {
        std::fclose(state_.file);
    }
}

void CrashHandler::setInfo(std::string_view name, std::string value) {
    std::scoped_lock lock(mutex_);
    const auto it = std::ranges::find(info_, name, &std::pair<std::string, std::string>::first);
    if (it != info_.end()) {
        it->second = std::move(value);
    } else {
        info_.emplace_back(std::string{name}, std::move(value));
    }

    std::string text;
    for (const auto& [n, v] : info_) {
        text += fmt::format("{}: {}\n", n, v);
    }
    copyText(state_.info, text);
}
}  // namespace mle
