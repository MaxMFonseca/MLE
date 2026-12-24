#pragma once

#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <cstdlib>
#include <string>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

using namespace mle;  // Only tests include this

/// An empty folder for one test. It stays when the test fails.
class TempDir final {
  public:
    MLE_NO_COPY_MOVE(TempDir)

    TempDir() {
        const auto& info = *::testing::UnitTest::GetInstance()->current_test_info();
        // CTest gives every entry its own MLE_USER_DIR, so two of them can run at the same time.
        const char* base = std::getenv("MLE_USER_DIR");
        path_ = base != nullptr ? Path{base} : std::filesystem::temp_directory_path() / "mle_tests";
        path_ /= fmt::format("{}.{}", info.test_suite_name(), info.name());
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        if (!::testing::Test::HasFailure()) {
            std::error_code ec;
            std::filesystem::remove_all(path_, ec);
        }
    }

    [[nodiscard]] const Path& path() const { return path_; }
    [[nodiscard]] Path operator/(const Path& name) const { return path_ / name; }

  private:
    Path path_;
};

/// An environment variable with another value until the end of the scope. An empty value removes it.
class ScopedEnv final {
  public:
    MLE_NO_COPY_MOVE(ScopedEnv)

    ScopedEnv(std::string name, const std::string& value) :
        name_(std::move(name)) {
        if (const char* old = std::getenv(name_.c_str()); old != nullptr) {
            old_ = old;
        }
        set(value);
    }
    ~ScopedEnv() { set(old_); }

  private:
    void set(const std::string& value) {
#ifdef _WIN32
        _putenv_s(name_.c_str(), value.c_str());
#else
        if (value.empty()) {
            unsetenv(name_.c_str());
        } else {
            setenv(name_.c_str(), value.c_str(), 1);
        }
#endif
    }

    std::string name_;
    std::string old_;
};
