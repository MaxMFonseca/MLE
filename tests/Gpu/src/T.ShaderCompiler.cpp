#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <utility>
#include <vector>

#include "GpuTest.h"
#include "World.h"

namespace {
const std::string START = "#version 460\n#extension GL_GOOGLE_include_directive : require\n";

/// What is wrong with this text, or nothing
std::string errorIn(const std::string& name, const std::string& text) {
    const auto shader_r = Pipelines::i().compiler().compile(name, text);
    return shader_r ? "" : shader_r.error();
}

usize filesInTemp() {
    usize ret = 0;
    for (const auto& path : unwrap(getEntriesInDirectory(std::filesystem::temp_directory_path()))) {
        ret += path.filename().string().starts_with("mle-") ? 1 : 0;
    }
    return ret;
}
}  // namespace

// Like a material: a text that nobody has written into a file, with files of the engine and of the game.
TEST(ShaderCompiler, ATextCanIncludeAllFiles) {
    const TempDir dir;  // Other programs with the engine write into the one of the system.
    const ScopedEnv linux_temp{"TMPDIR", toText(dir.path())};
    const ScopedEnv windows_temp{"TMP", toText(dir.path())};
    const usize files = filesInTemp();
    const auto shader_r = Pipelines::i().compiler().compile("materials/made.comp", START + R"(
#include "mle/shaders/heap.glsl"
#include "shaders/test.h"
layout(constant_id = 3) const int QUALITY = 1;
layout(local_size_x = 5) in;
MLE_PUSH(ConstantsPC, pc)
void main() { pc.values.data[0] = mleTex2D(QUALITY, LINEAR_CLAMP, vec2(0), 0); }
)");
    ASSERT_TRUE(shader_r.has_value()) << shader_r.error();
    const auto shader = Shader::read(*shader_r).value_or(Shader{});
    EXPECT_EQ(shader.stage, vk::ShaderStageFlagBits::eCompute);
    EXPECT_EQ(shader.push_bytes, sizeof(ConstantsPC));
    EXPECT_EQ(shader.group.front().value, 5U);
    ASSERT_EQ(shader.constants.size(), 1U);
    EXPECT_EQ(shader.constants.front().name, "QUALITY");
    EXPECT_EQ(filesInTemp(), files) << "It cleans up.";
}

TEST(ShaderCompiler, MessagesNameTheFileAndTheLine) {
    const ModFiles mod{{
        {"broken/header.glsl", "float good() { return 1; }\n#error Nobody may use this.\n"},
        {"broken/half.glsl", "#include \"broken/nowhere.glsl\"\n"},
    }};
    EXPECT_EQ(errorIn("a/typo.frag", START + "void main() {\n    colour = 1;\n}\n"), "a/typo.frag:4: 'colour' : undeclared identifier");
    EXPECT_EQ(errorIn("a/header.vert", START + "#include \"broken/header.glsl\"\nvoid main() {}\n"),
              "mods/bob/broken/header.glsl:2: '#error' : Nobody may use this .");
    EXPECT_EQ(errorIn("a/half.vert", START + "#include \"broken/half.glsl\"\nvoid main() {}\n"),
              "mods/bob/broken/half.glsl:1: '#include' : Could not process include directive for header name: broken/nowhere.glsl");
    EXPECT_EQ(errorIn("a/empty.frag", START), "a/empty.frag: Linking fragment stage: Missing entry point: Each stage requires one entry point");
    EXPECT_EQ(errorIn("a/body.frag", START + "void body();\nvoid main() { body(); }\n"),
              "a/body.frag: Linking fragment stage: No function definition (body) found: body(");
    EXPECT_TRUE(errorIn("a/nothing.comp", "").starts_with("a/nothing.comp: #version: compute shaders require")) << errorIn("a/nothing.comp", "");
    EXPECT_EQ(errorIn("a/shader.glsl", START + "void main() {}\n"), "a/shader.glsl is no shader, because its name does not end with .vert, .frag or .comp");
    EXPECT_EQ(errorIn("a.b/shader", START + "void main() {}\n"), "a.b/shader is no shader, because its name does not end with .vert, .frag or .comp");
}

TEST(ShaderCompiler, WarningsAreInTheLog) {
    const Log log;
    EXPECT_EQ(errorIn("a/odd.frag", START + "#extension GL_odd : enable\nvoid main() {}\n"), "");
    EXPECT_EQ(log.text(), "a/odd.frag:3: '#extension' : extension not supported: GL_odd\n");
}

TEST(ShaderCompiler, WithoutTheProgramThereIsAMessage) {
    auto& program = Pipelines::i().compiler().program_;
    const auto before = std::exchange(program, "/nowhere/glslang");
    EXPECT_EQ(errorIn("a.comp", START + "void main() {}\n"),
              "changed shaders cannot be compiled, because /nowhere/glslang does not start. It is a part of the Vulkan SDK");
    program = before;
}

TEST(ShaderCompiler, AFileThatIncludesItselfIsAMistake) {
    // The real compiler would take all memory, so it must not start.
    const ModFiles mod{{
        {"circle/a.glsl", "#include \"circle/b.glsl\"\n"},
        {"circle/b.glsl", "#include \"a.glsl\"\n"},
        {"circle/good.glsl", "#ifndef GOOD\n#define GOOD\n#include \"circle/good.glsl\"\n#endif\n"},
    }};
    auto& program = Pipelines::i().compiler().program_;
    const auto before = std::exchange(program, "/nowhere/glslang");
    EXPECT_EQ(errorIn("a.comp", START + "#include \"circle/a.glsl\"\nvoid main() {}\n"),
              "a.comp: mods/bob/circle/a.glsl includes itself without an end. It needs an #ifndef");
    program = before;
    EXPECT_EQ(errorIn("a.comp", START + "#include \"circle/good.glsl\"\nvoid main() {}\n"), "");
}

#ifndef _WIN32
TEST(ShaderCompiler, ACompilerThatDoesNotEndIsStopped) {
    const TempDir dir;
    const auto script = dir.path() / "sleep.sh";
    std::ofstream{script} << "#!/bin/sh\necho begin\nexec sleep 1000\n";
    std::filesystem::permissions(script, std::filesystem::perms::owner_all);
    auto& compiler = Pipelines::i().compiler();
    const auto program = std::exchange(compiler.program_, toText(script));
    const auto limit = std::exchange(compiler.time_limit_, 100ms);
    EXPECT_EQ(errorIn("a.comp", START + "void main() {}\n"), fmt::format("a.comp: \"{}\" was stopped, because it took longer than 100ms", toText(script)));
    compiler.program_ = program;
    compiler.time_limit_ = limit;
}
#endif

// Like in the build: a mod cannot break the shaders below it with a header.
TEST(ShaderCompiler, AShaderOnlySeesItsOwnLayerAndThoseBelow) {
    const ModFiles mod{{{"shaders/test.h", "#error Of the mod"}, {"shaders/other.comp", START + "#include \"shaders/test.h\"\n"}}};
    const auto of_the_game = ShaderCompiler::filesOf(Files::i().find("shaders/probe.comp").back());  // The compiled form comes first.
    std::vector<std::string> labels;
    std::ranges::transform(of_the_game, std::back_inserter(labels), &Files::File::label);
    // The last one is for C++, so nobody looks for it.
    EXPECT_EQ(labels, (std::vector<std::string>{"shaders/probe.comp", "mle/shaders/heap.glsl", "mle/shaders/shared.h", "", "shaders/test.h"}));
    auto& compiler = Pipelines::i().compiler();
    EXPECT_TRUE(compiler.compile(of_the_game).has_value()) << compiler.compile(of_the_game).error();
    const auto of_the_mod = ShaderCompiler::filesOf(Files::i().find("shaders/other.comp").front());
    EXPECT_EQ(compiler.compile(of_the_mod).error(), "mods/bob/shaders/test.h:1: '#error' : Of the mod");
}

TEST(ShaderCompiler, TheSameFilesAreOnlyCompiledOnce) {
    ModFiles mod{{{"once/header.glsl", "\n"}, {"once/a.comp", START + "#include \"once/header.glsl\"\nvoid main() {}\n"}}};
    auto& compiler = Pipelines::i().compiler();
    const auto compile = [&] { return compiler.compile(ShaderCompiler::filesOf(Files::i().find("once/a.comp").front())); };
    const auto first = compile();
    EXPECT_TRUE(first.has_value());
    const auto before = std::exchange(compiler.program_, "/nowhere/glslang");
    EXPECT_EQ(compile(), first);
    mod.write("once/header.glsl", "\n\n");
    mod.tell();
    EXPECT_FALSE(compile().has_value());
    compiler.program_ = before;
}

TEST(ShaderCompiler, FourThreadsAtTheSameTime) {
    ModFiles mod;
    for (const u32 i : {1, 2, 3}) {
        mod.write(fmt::format("many/{}.comp", i), START + fmt::format("layout(local_size_x = {}) in;\nvoid main() {{}}\n", i));
    }
    mod.tell();
    std::array<std::array<u32, 6>, 4> sizes{};
    {
        std::array<std::jthread, 4> threads;
        for (usize thread = 0; thread < threads.size(); ++thread) {
            threads.at(thread) = std::jthread([&mine = sizes.at(thread), thread] {
                for (usize i = 0; i < mine.size(); ++i) {
                    const auto source = Files::i().find(fmt::format("many/{}.comp", ((thread + i) % 3) + 1)).front();
                    const auto shader_r = Pipelines::i().compiler().compile(ShaderCompiler::filesOf(source));
                    mine.at(i) = shader_r ? Shader::read(*shader_r)->group.front().value : 0;
                }
            });
        }
    }
    for (usize thread = 0; thread < sizes.size(); ++thread) {
        for (usize i = 0; i < sizes.front().size(); ++i) {
            EXPECT_EQ(sizes.at(thread).at(i), ((thread + i) % 3) + 1);
        }
    }
}
