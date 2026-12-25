#pragma once

#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <cstdlib>
#include <string>

#include "mle/core/Files.h"
#include "mle/core/Paths.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

using namespace mle;  // Only tests include this

/// A folder of its own for each run. CTest gives every entry another one, so two of them can run at the same time.
inline Path testDir() {
    // Many tests hide MLE_USER_DIR, because it wins over the folder they want. A death test on Windows is a new process, and finds this one
    // again by the first variable.
    for (const auto* name : {"MLE_TEST_DIR", "MLE_USER_DIR"}) {
        if (const char* dir = std::getenv(name)) {
            return dir;
        }
    }
    return std::filesystem::temp_directory_path() / "mle_tests";
}

/// An empty folder for one test. It stays when the test fails.
class TempDir final {
  public:
    MLE_NO_COPY_MOVE(TempDir)

    TempDir() {
        const auto& info = *::testing::UnitTest::GetInstance()->current_test_info();
        path_ = testDir() / fmt::format("{}.{}", info.test_suite_name(), info.name());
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

/// The layers of the program, and above them a folder of the test as the game. For tests that start Files without Core.
inline std::vector<Files::Layer> layersWith(const Path& dir) {
    std::filesystem::create_directories(dir);
    auto layers = Files::readLayers(Paths::i().exe() / "layers.txt");
    layers.push_back({.name = "game", .path = dir, .watched = true});
    return layers;
}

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
