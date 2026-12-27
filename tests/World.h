#pragma once

#include <spdlog/fmt/ranges.h>

#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Core.h"
#include "mle/lua/Fn.h"
#include "mle/lua/TableReader.h"
// Needs Logger.h first.
#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/ostream_sink.h>

/// Takes everything that goes to the log while this object is there. World::start() makes a new log, so begin after it.
class Log final {
  public:
    MLE_NO_COPY_MOVE(Log)

    Log() {
        const auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(text_);
        sink->set_formatter(std::make_unique<spdlog::pattern_formatter>("%v", spdlog::pattern_time_type::local, "\n"));
        sinks_.push_back(sink);
        std::swap(sinks_, spdlog::default_logger()->sinks());
    }
    ~Log() { std::swap(sinks_, spdlog::default_logger()->sinks()); }

    [[nodiscard]] std::string text() const { return text_.str(); }

  private:
    std::ostringstream text_;
    std::vector<spdlog::sink_ptr> sinks_;  // Of the real log
};

/// A game, its player and his mods in an empty folder: game/, dlc/ice/, user/ and user/mods/. start() is a start of the program, without
/// a window, and a second one is the next start.
struct World {
    TempDir dir;
    ScopedEnv no_user_dir{"MLE_USER_DIR", ""};  // It would win over the folder of this test.

    std::string version = "1.4";  // Of the game
    std::vector<Files::Layer> layers{{.name = "game", .path = dir / "game", .watched = true}};
    std::vector<Path> mod_folders;       // More than the one of the player
    std::vector<std::string> mod_files;  // That every mod may have

    std::unique_ptr<Core> core;
    std::unique_ptr<Lua> lua;
    std::vector<std::string> loaded;  // What has run again in the last update()

    MLE_NO_COPY_MOVE(World)
    World() {
        std::filesystem::create_directories(dir / "game");
        std::filesystem::create_directories(dir / "user/mods");
    }
    ~World() { stop(); }

    void write(const std::string& file, std::string_view content) {
        const auto path = dir / file;
        std::filesystem::create_directories(path.parent_path());
        std::filesystem::remove(path);  // Linux waits for the disk when somebody writes over an old file.
        std::ofstream{path, std::ios::binary} << content;
        time_ += 1s;  // Every change gets a time of its own, however fast the test is.
        std::filesystem::last_write_time(path, time_);
    }
    /// A file of a mod. The mod.txt comes by itself.
    void mod(const std::string& id, const std::string& file, std::string_view content) {
        const auto folder = "user/mods/" + id + "/";
        if (!std::filesystem::exists(dir / (folder + "mod.txt"))) {
            write(folder + "mod.txt", "id = " + id + "\nversion = 1.0\n");
        }
        write(folder + file, content);
    }
    void remove(const std::string& file) const { std::filesystem::remove(dir / file); }

    void start(std::vector<std::string> args = {}) {
        stop();
        args.insert(args.begin(), "game");
        std::vector<char*> argv;
        std::ranges::transform(args, std::back_inserter(argv), [](auto& arg) { return arg.data(); });
        core = std::make_unique<Core>(Core::CI{.argc = as<int>(argv.size()),
                                               .argv = argv.data(),
                                               .user_dir = dir / "user",
                                               .version = version,
                                               .layers = layers,
                                               .mod_folders = mod_folders,
                                               .mod_files = mod_files});
        lua = std::make_unique<Lua>();
        lua->init();
    }
    void stop() {
        lua.reset();
        core.reset();
    }

    /// One look at all files, without the pause between two of them. Returns what the one before has found.
    static std::vector<std::string> look() {
        auto& files = Files::i();
        const auto wait = [&] {
            if (!files.job_.done()) {
                Jobs::i().wait(files.job_);
            }
        };
        wait();
        if (files.watch_) {
            files.watch_->next = {};
        }
        auto ret = files.takeChanged();
        wait();
        return ret;
    }
    /// Looks until everything counts that has changed: the first look sees it, the second one that nobody writes any more, and the third call
    /// returns that. Returns the names of the files.
    static std::vector<std::string> takeChanged() {
        std::vector<std::string> ret;
        for (int i = 0; i < 3; ++i) {
            std::ranges::copy(look(), std::back_inserter(ret));
        }
        return ret;
    }
    /// Does what the main loop does with changed files. Returns their names.
    std::vector<std::string> update() {
        const auto changed = takeChanged();
        Mods::i().check(changed);
        loaded = lua->reload(changed);
        return changed;
    }

    [[nodiscard]] static std::string text(const std::string& name) { return Files::i().readText(name).value_or("nothing"); }
    /// The value of some Lua code as a text
    [[nodiscard]] std::string eval(const std::string& code) const {
        const auto value_r = lua->run(code);
        return value_r ? lua::toString(*value_r) : "error";
    }

    /// The first line of every mistake in Lua files
    [[nodiscard]] std::string errors() const {
        std::string ret;
        for (const auto& error : lua->errors()) {
            ret += error.substr(0, error.find("\nstack traceback")) + "\n";
        }
        return ret;
    }
    /// What is wrong with mods. Paths begin in the folder of this test.
    [[nodiscard]] std::string problems() const {
        return shortened(fmt::format("{}{}", fmt::join(Mods::i().problems(), "\n"), Mods::i().problems().empty() ? "" : "\n"));
    }
    [[nodiscard]] std::string shortened(std::string text) const {
        const auto start = fmt::format("{}/", dir.path());
        for (auto at = text.find(start); at != std::string::npos; at = text.find(start, at)) {
            text.erase(at, start.size());
        }
        return text;
    }

  private:
    std::filesystem::file_time_type time_ = std::filesystem::file_time_type::clock::now();
};
