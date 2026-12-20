#pragma once

#include <spdlog/fmt/ranges.h>

#include <fstream>

#include "TestUtils.h"
#include "mle/core/Files.h"
#include "mle/core/Jobs.h"
#include "mle/core/Paths.h"
#include "mle/lua/Fn.h"

/// A Lua state with the files of the engine, and an empty folder as the game. Without workers, a look at the files has happened at once.
class LuaTest : public ::testing::Test {
  protected:
    TempDir dir_;
    ServiceScope<Paths> paths_{Paths::CI{.user_dir = dir_ / "user"}};
    ServiceScope<Jobs> jobs_{Jobs::CI{.workers = 0}};
    ServiceScope<Files> files_{layersWith(dir_ / "game")};
    Lua lua_;
    int count_ = 0;  // How often Lua has called count()

    void SetUp() override {
        lua_.init();
        lua_.setGlobal("count", [this] { return ++count_; });
    }

    /// Writes a Lua file and waits until it counts. Returns the names of the files that have changed.
    std::vector<std::string> write(const std::string& module, std::string_view code) {
        const auto path = dir_ / "game" / (module + ".lua");
        std::filesystem::create_directories(path.parent_path());
        std::ofstream{path, std::ios::binary} << code;
        time_ += 1s;  // Every change gets a new time, however fast the test is.
        std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() + time_);
        std::vector<std::string> changed;
        for (int i = 0; i < 3; ++i) {  // A file has to look the same twice in a row.
            Files::i().watch_->next = {};
            std::ranges::copy(Files::i().takeChanged(), std::back_inserter(changed));
        }
        return changed;
    }

    /// Value of an expression.
    sol::object eval(const std::string& code) {
        const auto value_r = lua_.run(code);
        EXPECT_TRUE(value_r.has_value()) << code;
        return value_r.value_or(sol::object{});
    }
    template <typename T>
    T eval(const std::string& code) {
        const auto value_r = lua::to<T>(eval(code));
        EXPECT_TRUE(value_r.has_value()) << code << ": " << value_r.error_or("");
        return value_r.value_or(T{});
    }

    /// The first line of the only error there was. Forgets it.
    std::string takeError() {
        EXPECT_EQ(lua_.errors().size(), 1U) << fmt::format("{}", fmt::join(lua_.errors(), "\n"));
        const auto text = lua_.errors().empty() ? std::string{} : lua_.errors().front();
        lua_.clearErrors();
        return text.substr(0, text.find('\n'));
    }

  private:
    std::chrono::seconds time_{};
};
