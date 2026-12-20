#include "ShaderCompiler.h"

#include <SDL3/SDL_process.h>
#include <SDL3/SDL_thread.h>
#include <spdlog/fmt/chrono.h>
#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>
#include <utility>

#include "mle/core/Logger.h"
#include "mle/core/Threads.h"
#include "mle/utils/File.h"
#include "mle/utils/RNG.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
using Compiled = ShaderCompiler::Compiled;

/// Looks for everything that a shader includes, at the same places as the compiler.
class Includes {
  public:
    void addFile(const Files::File& file) {
        files_.push_back(file);
        if (const auto bytes_r = Files::i().read(file)) {
            const std::string_view text{rAs<const char*>(bytes_r->data()), bytes_r->size()};
            const bool has_condition = std::ranges::any_of(split(text, '\n'), [](auto line) { return directiveOf(line).starts_with("#if"); });
            open_.push_back({.file = file, .has_condition = has_condition});
            addText(text, file.layer);
            open_.pop_back();
        }
    }
    /// Like in the build, files of a layer only see those of their own and the lower ones.
    void addText(std::string_view text, usize layer) {
        for (const auto line : split(text, '\n')) {
            const auto parts = split(line, '"');
            if (parts.size() < 3 || directiveOf(parts.front()) != "#include") {
                continue;
            }
            const std::string name{parts[1]};
            const auto file = find(name, layer);
            if (file) {
                checkCircle(*file);
            }
            const bool is_near = !open_.empty() && (!name.contains('/') || name.starts_with(".."));
            const auto missing = is_near ? nextTo(open_.back().file, name) : name;
            if (std::ranges::contains(files_, file ? file->name : missing, &Files::File::name)) {
                continue;
            }
            if (file) {
                addFile(*file);
            } else {
                files_.push_back({.name = missing, .label = {}, .packed = {}});
            }
        }
    }

    [[nodiscard]] std::vector<Files::File>& files() { return files_; }
    [[nodiscard]] const std::vector<Files::File>& files() const { return files_; }
    /// A file that includes itself again and again, or nothing. The compiler would take all memory of the computer.
    [[nodiscard]] const std::string& endless() const { return endless_; }

  private:
    struct Open {
        Files::File file;
        bool has_condition = false;  // There is an #if, #ifdef or #ifndef in it.
    };

    static std::string directiveOf(std::string_view line) {
        std::string ret{line};
        std::erase_if(ret, isSpace);
        return ret;
    }
    static std::string nextTo(const Files::File& file, const std::string& name) { return toText((Path{file.name}.parent_path() / name).lexically_normal()); }
    /// First next to the files that are open, the last one first.
    [[nodiscard]] std::optional<Files::File> find(const std::string& name, usize layer) const {
        for (const auto& open : open_ | std::views::reverse) {
            const auto found = Files::i().find(nextTo(open.file, name));
            if (const auto file = std::ranges::find(found, open.file.layer, &Files::File::layer); file != found.end()) {
                return *file;
            }
        }
        const auto found = Files::i().find(name);
        const auto file = std::ranges::find_if(found, [layer](const Files::File& f) { return f.layer <= layer; });
        return file != found.end() ? std::optional{*file} : std::nullopt;
    }
    void checkCircle(const Files::File& file) {
        const auto first = std::ranges::find(open_, file.label, [](const Open& open) { return open.file.label; });
        if (first != open_.end() && std::none_of(first, open_.end(), [](const Open& open) { return open.has_condition; })) {
            endless_ = file.label;
        }
    }

  private:
    std::vector<Files::File> files_;
    std::vector<Open> open_;  // Each one includes the next.
    std::string endless_;
};

/// .vert, .frag or .comp, or nothing when a name ends with something else
std::string_view endingOf(std::string_view name) {
    constexpr std::array<std::string_view, 3> KINDS = {".vert", ".frag", ".comp"};
    const auto* const kind = std::ranges::find_if(KINDS, [name](std::string_view ending) { return name.ends_with(ending); });
    return kind != KINDS.end() ? *kind : std::string_view{};
}

Path pathOf(const Files::File& file) {
    return Files::i().layers()[file.layer].path / file.packed.path;
}

/// For a file that nobody else has.
Path tempFile(std::string_view ending) {
    auto& rng = ThreadRNG::i();
    std::error_code ec;
    return std::filesystem::temp_directory_path(ec) / fmt::format("mle-{:08x}{:08x}{}", rng.next(), rng.next(), ending);
}

struct Printed {
    std::string text;
    bool has_ended = true;  ///< False: it took too long.
};
/// Runs a program, without a shell, and waits for its end. Returns nothing when it cannot be started.
std::optional<Printed> run(const std::vector<std::string>& args, std::chrono::milliseconds time_limit) {
    std::vector<const char*> argv;
    std::ranges::transform(args, std::back_inserter(argv), [](const std::string& arg) { return arg.c_str(); });
    argv.push_back(nullptr);
    const auto info = SDL_CreateProperties();
    SDL_SetPointerProperty(info, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, as<void*>(argv.data()));
    SDL_SetNumberProperty(info, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(info, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#ifdef _WIN32
    SDL_SetBooleanProperty(info, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);  // Without this, a console opens in front of the game each time.
#endif
    auto* const process = SDL_CreateProcessWithProperties(info);
    SDL_DestroyProperties(info);
    std::optional<Printed> ret;
    if (process != nullptr) {
        ret.emplace();
        auto* const output = SDL_GetProcessOutput(process);
        const Stopwatch time;
        std::array<char, 4096> part{};
        bool is_open = true;
        while (is_open || !SDL_WaitProcess(process, false, nullptr)) {
            if (time.elapsed<std::chrono::milliseconds>() > time_limit) {
                ret->has_ended = false;
                SDL_KillProcess(process, true);
                SDL_WaitProcess(process, true, nullptr);
                break;
            }
            const usize size = is_open ? SDL_ReadIO(output, part.data(), part.size()) : 0;
            ret->text.append(part.data(), size);
            is_open = is_open && (size > 0 || SDL_GetIOStatus(output) == SDL_IO_STATUS_NOT_READY);
            if (size == 0) {
                SDL_Delay(1);
            }
        }
        SDL_DestroyProcess(process);
    }
    if (threads::currentRole() != ThreadRole::MAIN) {
        SDL_CleanupTLS();  // Otherwise the text of the last error stays when this thread ends. SDL only cleans up after its own threads.
    }
    return ret;
}

/// The error that the compiler has printed, or its warnings, with the names that files have in all other messages.
std::string readable(std::string_view printed, const std::string& name, const std::vector<std::pair<std::string, std::string>>& names) {
    constexpr std::string_view ERROR_START = "ERROR: ";
    constexpr std::string_view WARNING_START = "WARNING: ";
    std::vector<std::string> lines;
    bool is_error = false;
    bool has_place = false;
    for (const auto line : split(printed, '\n')) {
        auto text = trim(line);
        if (is_error) {
            // The compiler stops at the first error, and all others only come from that.
            if (!line.starts_with(' ')) {
                break;
            }
            lines.back() += fmt::format(" {}", text);
            continue;
        }
        if (text.starts_with(ERROR_START)) {
            is_error = true;
            lines.clear();
            text.remove_prefix(ERROR_START.size());
        } else if (text.starts_with(WARNING_START)) {
            text.remove_prefix(WARNING_START.size());
        }
        if (text.empty()) {
            continue;
        }
        auto& added = lines.emplace_back(text);
        for (const auto& [path, label] : names) {
            if (added.starts_with(path + ':')) {
                added.replace(0, path.size(), label);
                has_place = true;
            }
        }
    }
    const auto ret = fmt::format("{}", fmt::join(lines, "\n"));
    return ret.empty() || has_place ? ret : fmt::format("{}: {}", name, ret);
}

/// `includes` begins with the source, or only has what a text includes. All of it may come from this layer and those below.
Compiled compileFile(const std::string& program, std::chrono::milliseconds time_limit, const Path& source, const std::string& name, usize layer,
                     const Includes& includes) {
    if (endingOf(name).empty()) {
        return std::unexpected(fmt::format("{} is no shader, because its name does not end with .vert, .frag or .comp", name));
    }
    if (!includes.endless().empty()) {
        return std::unexpected(fmt::format("{}: {} includes itself without an end. It needs an #ifndef", name, includes.endless()));
    }
    // The same options as in cmake/MLEResources.cmake
    const auto result = tempFile(".spv");
    std::vector<std::string> args{program, "--quiet", "--target-env", "vulkan1.3", "-V"};
    if (IS_DEBUG_BUILD) {
        args.emplace_back("-g");
    }
    for (usize i = layer + 1; i > 0; --i) {
        args.push_back("-I" + toText(Files::i().layers()[i - 1].path));
    }
    args.insert(args.end(), {"-o", toText(result), toText(source)});
    const auto printed = run(args, time_limit);
    if (!printed) {
        return std::unexpected(fmt::format("changed shaders cannot be compiled, because {} does not start. It is a part of the Vulkan SDK", program));
    }

    std::error_code ec;
    if (!printed->has_ended) {
        std::filesystem::remove(result, ec);
        return std::unexpected(fmt::format("{}: \"{}\" was stopped, because it took longer than {}", name, program, time_limit));
    }

    std::vector<std::pair<std::string, std::string>> names{{toText(source), name}};
    std::ranges::transform(includes.files(), std::back_inserter(names), [](const Files::File& file) { return std::pair{toText(pathOf(file)), file.label}; });
    const auto text = readable(printed->text, name, names);
    if (!std::filesystem::exists(result, ec)) {
        return std::unexpected(text.empty() ? fmt::format("{}: \"{}\" stopped without a message", name, program) : text);
    }
    if (!text.empty()) {
        MLE_W("{}", text);
    }
    auto bytes_r = readFileBytes(result);
    std::filesystem::remove(result, ec);
    return bytes_r ? Compiled{std::move(*bytes_r)} : std::unexpected(fmt::format("{} is compiled, but {} cannot be read", name, result));
}
}  // namespace

/// At the same places where the build looks for it
std::string ShaderCompiler::find() {
    if (const char* sdk = std::getenv("VULKAN_SDK")) {
        for (const auto* const name : {"bin/glslangValidator", "bin/glslangValidator.exe"}) {
            std::error_code ec;
            if (const auto path = Path{sdk} / name; std::filesystem::exists(path, ec)) {
                return toText(path);
            }
        }
    }
    return "glslangValidator";
}

std::vector<Files::File> ShaderCompiler::filesOf(const Files::File& source) {
    Includes ret;
    ret.addFile(source);
    return std::move(ret.files());
}

Compiled ShaderCompiler::compile(const std::vector<Files::File>& files) {
    const auto& source = files.front();
    auto& known = [&]() -> Known& {
        std::scoped_lock lock(mutex_);
        return known_[source.label];
    }();
    std::scoped_lock lock(known.mutex);
    if (known.files != files) {
        Includes includes;
        includes.addFile(source);
        known.result = compileFile(program_, time_limit_, pathOf(source), source.label, source.layer, includes);
        known.files = files;
    }
    return known.result;
}

std::vector<Files::File> ShaderCompiler::filesOf(std::string_view text) {
    Includes ret;
    ret.addText(text, Files::i().layers().size() - 1);
    return std::move(ret.files());
}

Compiled ShaderCompiler::compile(const std::string& name, std::string_view text) const {
    const auto source = tempFile(endingOf(name));
    if (isError(writeFileAtomic(source, text))) {
        return std::unexpected(fmt::format("{} cannot be compiled, because {} cannot be written", name, source));
    }
    const usize layer = Files::i().layers().size() - 1;
    Includes includes;
    includes.addText(text, layer);
    auto ret = compileFile(program_, time_limit_, source, name, layer, includes);
    std::error_code ec;
    std::filesystem::remove(source, ec);
    return ret;
}

std::string ShaderCompiler::changedHeader(const std::vector<Files::File>& files) {
    std::scoped_lock lock(mutex_);
    for (const auto& file : files) {
        if (!file.name.ends_with(".h") || file.label.empty()) {
            continue;
        }
        const auto text_r = Files::i().read(file);
        if (text_r && headers_.try_emplace(file.label, *text_r).first->second != *text_r) {
            return file.label;
        }
    }
    return {};
}
}  // namespace mle
