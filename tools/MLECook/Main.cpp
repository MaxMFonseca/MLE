#include <algorithm>
#include <expected>
#include <filesystem>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "mle/cook/Build.h"
#include "mle/cook/Check.h"
#include "mle/cook/Describe.h"
#include "mle/cook/Pack.h"
#include "mle/core/Files.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
#include "mle/core/Words.h"
#include "mle/utils/Enum.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

using namespace mle;

namespace {
constexpr std::string_view HELP = R"(MLECook build <folder> --out <folder> [--quality fast|best]
    Cooks the models and pictures in a folder that have changed: enemies/orc.glb becomes enemies/orc.glb.cooked. The rules are in the file
    cook.lua in the folder. The quality best is for a release, takes much longer, and stays until a source changes.

MLECook list <file.cooked>...
    Shows what is in a cooked file.

MLECook check <folder or layers.txt>...
    Finds names of files in Lua files that do not exist. The layers.txt next to a game has all of its folders. Put mods behind it.

MLECook pack <folder>... --out <file.zip> [--quality fast|best]
    Makes a zip file for players of the folder of a game, the one with its cooked files and the one with its compiled shaders. It has no
    sources in it.

All of them: --jobs <number> is how many processor cores they may use. Without it, they use all.
)";

struct Arguments {
    std::string_view command;
    std::vector<Path> inputs{};
    Path out{};
    std::optional<cook::Quality> quality{};
    i32 jobs = as<i32>(std::max(std::thread::hardware_concurrency(), 1U));
};

/// Or what is wrong
std::expected<Arguments, std::string> parse(std::span<char* const> args) {
    Arguments ret{.command = args.empty() ? "" : args[0]};
    for (usize i = 1; i < args.size(); ++i) {
        const std::string_view name = args[i];
        if (!name.starts_with("--")) {
            ret.inputs.emplace_back(name);
            continue;
        }
        const std::string_view value = ++i < args.size() ? args[i] : "";
        const auto jobs_r = strTo<i32>(value);
        const auto quality = enumFrom<cook::Quality>(value);
        if (name == "--out" && !value.empty()) {
            ret.out = value;
        } else if (name == "--quality" && quality) {
            ret.quality = quality;
        } else if (name == "--jobs" && jobs_r.value_or(0) > 0) {
            ret.jobs = *jobs_r;
        } else {
            return std::unexpected(fmt::format("\"{} {}\" is not possible", name, value));
        }
    }
    const bool needs_out = ret.command == "build" || ret.command == "pack";
    if (!needs_out && ret.command != "list" && ret.command != "check") {
        return std::unexpected(ret.command.empty() ? "" : fmt::format("there is no command \"{}\"", ret.command));
    }
    if (ret.inputs.empty() || (ret.command == "build" && ret.inputs.size() > 1) || needs_out == ret.out.empty()) {
        return std::unexpected(fmt::format("these are not the arguments for {}", ret.command));
    }
    return ret;
}

std::vector<std::string> build(const Arguments& args) {
    const Stopwatch time;
    auto result = cook::buildFolder({.from = args.inputs[0], .to = args.out, .quality = args.quality.value_or(cook::Quality::FAST)});
    if (result.errors.empty() || result.sources > 0) {
        MLE_I("{}: {} sources, {} cooked, {} removed, after {:.2f} s", args.inputs[0], result.sources, result.cooked, result.removed, time.elapsedSecFloat());
    }
    return std::move(result.errors);
}

std::vector<std::string> list(const Arguments& args) {
    std::vector<std::string> errors;
    for (const auto& path : args.inputs) {
        if (std::error_code ec; !std::filesystem::exists(path, ec)) {
            errors.push_back(fmt::format("there is no {}", path));
            continue;
        }
        const auto bytes = readFileBytes(path).value_or(Bytes{});
        const auto file_r = cook::File::open(bytes);
        if (file_r) {
            fmt::print("{}: {}", path, cook::describe(*file_r));
        } else {
            errors.push_back(fmt::format("{}: {}", path, file_r.error()));
        }
    }
    return errors;
}

std::vector<std::string> check(const Arguments& args) {
    std::vector<Files::Layer> layers;
    for (const auto& path : args.inputs) {
        if (std::error_code ec; !std::filesystem::exists(path, ec)) {
            return {fmt::format("there is no {}", path)};
        }
        if (path.filename() == Words::LAYERS_FILE) {
            std::ranges::move(Files::readLayers(path), std::back_inserter(layers));
        } else {
            const bool is_game = layers.empty();
            layers.push_back({.name = is_game ? std::string{Words::GAME} : fmt::format("{}{}", Words::MODS, path.stem()), .path = path});
        }
    }
    const ServiceScope<Files> files{std::move(layers)};
    return cook::findWrongNames();
}

std::vector<std::string> run(const Arguments& args) {
    if (args.command == "build") {
        return build(args);
    }
    if (args.command == "list") {
        return list(args);
    }
    if (args.command == "check") {
        return check(args);
    }
    return cook::packFolders({.folders = args.inputs, .to = args.out, .quality = args.quality.value_or(cook::Quality::BEST)});
}
}  // namespace

int main(int argc, char** argv) {
    spdlog::set_pattern("%^%l:%$ %v");
    const auto args_r = parse(std::span{argv, as<usize>(argc)}.subspan(1));
    if (!args_r) {
        fmt::print("{}{}{}", args_r.error(), args_r.error().empty() ? "" : "\n\n", HELP);
        return 2;
    }
    spdlog::set_level(spdlog::level::warn);                                // Nobody has to know that Jobs has started.
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = args_r->jobs - 1}};  // This thread works too.
    spdlog::set_level(spdlog::level::info);
    const auto errors = run(*args_r);
    for (const auto& error : errors) {
        MLE_E("{}", error);
    }
    return errors.empty() ? 0 : 1;
}
