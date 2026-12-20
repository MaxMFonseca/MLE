#include "Terminal.h"

#include <array>
#include <cerrno>

#ifdef _WIN32
#include "mle/core/Threads.h"
#include "mle/utils/Windows.h"
#else
#include <poll.h>
#include <unistd.h>
#endif

namespace mle {
std::vector<std::string> Terminal::takeLines(std::string& text) {
    std::vector<std::string> ret;
    usize start = 0;
    for (usize end = text.find('\n'); end != std::string::npos; end = text.find('\n', start)) {
        const auto line = std::string_view{text}.substr(start, end - start);
        ret.emplace_back(line.substr(0, line.size() - (line.ends_with('\r') ? 1 : 0)));
        start = end + 1;
    }
    text.erase(0, start);
    if (text.size() > LONGEST) {
        text.clear();
    }
    return ret;
}

#ifdef _WIN32
Terminal::Terminal() {
    thread_ = std::thread{[this] {
        threads::setCurrent(ThreadRole::OTHER, "terminal");
        while (!ends_ && read()) {
        }
        has_ended_ = true;
    }};
}

Terminal::~Terminal() {
    ends_ = true;
    while (!has_ended_) {  // More than once, because it may be just before the call that waits.
        CancelSynchronousIo(thread_.native_handle());
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }
    thread_.join();
}

bool Terminal::read() {
    std::array<char, 4096> buffer{};
    DWORD size = 0;
    if (ReadFile(GetStdHandle(STD_INPUT_HANDLE), buffer.data(), as<DWORD>(buffer.size()), &size, nullptr) == 0 || size == 0) {
        std::scoped_lock lock(mutex_);
        text_ += text_.empty() ? "" : "\n";  // The last line may have no end.
        return false;
    }
    std::scoped_lock lock(mutex_);
    text_.append(buffer.data(), size);
    return true;
}

std::vector<std::string> Terminal::lines() {
    std::scoped_lock lock(mutex_);
    return takeLines(text_);
}
#else
Terminal::Terminal() = default;
Terminal::~Terminal() = default;

bool Terminal::read() {
    std::array<char, 4096> buffer{};
    const auto size = ::read(STDIN_FILENO, buffer.data(), buffer.size());
    if (size > 0) {
        text_.append(buffer.data(), as<usize>(size));
    }
    return size > 0 || (size < 0 && (errno == EINTR || errno == EAGAIN));
}

std::vector<std::string> Terminal::lines() {
    constexpr int MOST = 16;  // So a program that writes without an end cannot keep us here.
    for (int i = 0; i < MOST && is_open_; ++i) {
        // A program in the background that reads from the terminal gets stopped.
        if (isatty(STDIN_FILENO) != 0 && tcgetpgrp(STDIN_FILENO) != getpgrp()) {
            break;
        }
        pollfd input{.fd = STDIN_FILENO, .events = POLLIN, .revents = 0};
        if (poll(&input, 1, 0) <= 0) {
            break;
        }
        is_open_ = read();
        text_ += !is_open_ && !text_.empty() ? "\n" : "";  // The last line may have no end.
    }
    return takeLines(text_);
}
#endif
}  // namespace mle
