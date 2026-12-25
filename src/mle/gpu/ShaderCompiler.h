#pragma once

#include <chrono>
#include <expected>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "mle/core/CVar.h"
#include "mle/core/Consts.h"
#include "mle/core/Files.h"
#include "mle/utils/Utils.h"

namespace mle {
/// Compiles shaders while the program runs, for whoever changes them. glslangValidator from the Vulkan SDK does the work, like in the build,
/// as a process of its own.
///
/// Players do not have it, and a computer without it still has the shaders that the build has compiled. Any thread, but it takes a moment.
class ShaderCompiler final {
  public:
    MLE_NO_COPY_MOVE(ShaderCompiler)
    ShaderCompiler() = default;
    ~ShaderCompiler() = default;

    /// SPIR-V, or what is wrong, with the place: shaders/blur.comp:12: 'uvv' : undeclared identifier
    using Compiled = std::expected<Bytes, std::string>;

    /// The setting gpu.compile_shaders. The functions below work without it too.
    [[nodiscard]] bool on() const { return on_.get(); }

    /// The source of a shader and everything that it includes. A file that is not there is in the list too, with nothing but its name.
    [[nodiscard]] static std::vector<Files::File> filesOf(const Files::File& source);
    /// Takes that list. As long as nothing in it changes, asking again is cheap. The source must be no part of a zip file.
    [[nodiscard]] Compiled compile(const std::vector<Files::File>& files);

    /// What a text includes that is no file
    [[nodiscard]] static std::vector<Files::File> filesOf(std::string_view text);
    /// Compiles such a text. The name is for messages, and its ending tells the kind of shader: .vert, .frag or .comp.
    [[nodiscard]] Compiled compile(const std::string& name, std::string_view text) const;

    /// The label of a .h file in such a list that has changed since this program has used it for the first time, or nothing. C++ still has the
    /// old structs, so new shaders with this file do not fit to the program.
    [[nodiscard]] std::string changedHeader(const std::vector<Files::File>& files);

  private:
    static std::string find();

    struct Known {
        std::mutex mutex;  // Whoever wants the same shader at the same time waits for it.
        std::vector<Files::File> files;
        Compiled result;
    };

  private:
    CVar<bool> on_{"gpu.compile_shaders", IS_DEBUG_BUILD, "Compiles shaders again when their files change. Needs the Vulkan SDK", {.saved = true}};
    std::string program_ = find();
    std::chrono::milliseconds time_limit_ = 20s;  // For one shader

    std::mutex mutex_;
    std::map<std::string, Known> known_;    // By the label of the source. Nothing is ever removed.
    std::map<std::string, Bytes> headers_;  // What was in them the first time, by their labels
};
}  // namespace mle
