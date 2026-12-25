#include <algorithm>
#include <array>
#include <latch>
#include <mutex>
#include <ranges>
#include <set>
#include <thread>
#include <vector>

#include "GpuTest.h"
#include "World.h"

namespace {
/// What is wrong with it, or nothing. Waits until it is compiled.
std::string errorOf(const AnyPipeline& pipeline) {
    const auto res = pipeline.waitReady();
    EXPECT_EQ(pipeline.ready(), !isError(res));
    // errors() names only one of several pipelines with the same mistake.
    std::scoped_lock lock(Pipelines::i().mutex_);
    const auto& errors = Pipelines::i().errors_;
    const auto found = std::ranges::find(errors, pipeline.pipeline_, &std::pair<const detail::Pipeline*, std::string>::first);
    return found == errors.end() ? "" : found->second;
}

std::string compiled(std::string_view name) {
    return unwrap(Files::i().readText(name));
}

/// What constants.comp says with these constants: their values, how many groups have run, and how large they are.
struct Said {
    vec4f values;
    std::vector<u32> groups;
};
Said run(const ComputePipeline<ConstantsPC>& pipeline, vec2u size) {
    const auto values = unwrap(Gpu::i().upload(BufferCI{.name = "Values"}, Bytes(sizeof(vec4f))));
    const auto groups = unwrap(Gpu::i().upload(BufferCI{.name = "Groups"}, Bytes(2 * sizeof(u32))));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    runFrame([&](GpuFrame& frame) {
        Commands cmd{frame.cmd()};
        cmd.bind(pipeline, {.values = values->address(), .groups = groups->address()});
        cmd.dispatchPixels(size);
    });
    return {.values = readValues<vec4f>(*values).front(), .groups = readValues<u32>(*groups)};
}
}  // namespace

TEST(Pipelines, ErrorsSayWhatIsWrong) {
    const CompilerOn off{false};
    const ModFiles mod{{
        {"broken/empty.comp.spv", {}},
        {"broken/text.comp.spv", "void main() {}"},
        {"broken/half.comp.spv",
         [] {
             auto ret = compiled("shaders/probe.comp");
             ret.resize(ret.size() / 8 * 4);
             return ret;
         }()},
        {"broken/source.comp", "void main() {}"},
    }};
    auto& pipelines = Pipelines::i();
    const auto compute = [&]<typename PC>(PC, const std::string& name, const std::string& shader, const ShaderConstants& constants = {}) {
        return errorOf(pipelines.add<PC>(ComputeCI{.name = name, .shader = shader, .constants = constants}));
    };
    EXPECT_EQ(compute(ProbePC{}, "No file", "shaders/prob.comp"), "there is no file \"shaders/prob.comp\", did you mean \"shaders/probe.comp\"?");
    EXPECT_EQ(compute(CornersPC{}, "Other struct", "shaders/probe.comp"), "shaders/probe.comp.spv has 24 bytes of push constants, but mle::CornersPC has 8");
    EXPECT_EQ(compute(NoPush{}, "No struct", "shaders/probe.comp"), "shaders/probe.comp.spv has 24 bytes of push constants, but mle::NoPush has 0");
    EXPECT_EQ(compute(ProbePC{}, "Matrix", "shaders/matrix.comp"), "shaders/matrix.comp.spv has 40 bytes of push constants, but mle::ProbePC has 24");
    EXPECT_EQ(compute(ProbePC{}, "Not needed", "shaders/nothing.comp"), "no shader of it has push constants, but mle::ProbePC is for them");
    EXPECT_EQ(compute(ProbePC{}, "Too large", "shaders/large.comp"), "shaders/large.comp.spv has 132 bytes of push constants, but only 128 are possible");
    EXPECT_EQ(compute(ConstantsPC{}, "Small", "shaders/small.comp"),
              "shaders/small.comp.spv has 8 or 16 bit types in its push constants, and most AMD drivers for Windows cannot read them there");
    EXPECT_EQ(compute(ConstantsPC{}, "Typo", "shaders/constants.comp", {{"QUALTY", 2}}), "there is no constant \"QUALTY\", did you mean \"QUALITY\"?");
    EXPECT_EQ(compute(ConstantsPC{}, "Half", "shaders/constants.comp", {{"QUALITY", 2.5}}), "the constant \"QUALITY\" is of type INT and cannot be 2.5");
    EXPECT_EQ(compute(ConstantsPC{}, "Negative", "shaders/constants.comp", {{"COUNT", -1}}), "the constant \"COUNT\" is of type UINT and cannot be -1");
    EXPECT_EQ(compute(NoPush{}, "Other kind", "shaders/red.frag"), "shaders/red.frag.spv is no compute shader");
    EXPECT_EQ(compute(ProbePC{}, "Empty", "broken/empty.comp"), "mods/bob/broken/empty.comp.spv is damaged");
    EXPECT_EQ(compute(ProbePC{}, "Text", "broken/text.comp"), "mods/bob/broken/text.comp.spv is damaged");
    EXPECT_EQ(compute(ProbePC{}, "Half a file", "broken/half.comp"), "mods/bob/broken/half.comp.spv is damaged");
    std::string includes;
    for (const auto& layer : Files::i().layers() | std::views::reverse) {
        includes += fmt::format(" \"-I{}\"", toText(layer.path));
    }
    EXPECT_EQ(compute(ProbePC{}, "Source", "broken/source.comp"),
              fmt::format("mods/bob/broken/source.comp is not compiled: glslangValidator --target-env vulkan1.3{} -V broken/source.comp -o "
                          "broken/source.comp.spv",
                          includes));

    const auto graphics = [&](GraphicsCI ci) {
        ci.vert = ci.vert.empty() ? "shaders/corners.vert" : ci.vert;
        return errorOf(pipelines.add<CornersPC>(ci));
    };
    const std::string frag = "shaders/color.frag";
    EXPECT_EQ(graphics({.name = "No output", .vert = "", .frag = frag, .colors = {Fmt::RGBA8, Fmt::RGBA8}}),
              "shaders/color.frag.spv has no output for color 1: layout(location = 1) out");
    EXPECT_EQ(graphics({.name = "Both", .vert = "shaders/a.vert", .frag = "shaders/b.frag", .colors = {Fmt::RGBA8}}),
              "there is no file \"shaders/a.vert\"; there is no file \"shaders/b.frag\"");
    EXPECT_EQ(graphics({.name = "Forgotten", .vert = "", .colors = {Fmt::RGBA8}}), "it has colors, but no fragment shader");
    EXPECT_EQ(graphics({.name = "Blocks", .vert = "", .frag = frag, .colors = {Fmt::BC7}}), "no color can be drawn into BC7");
    EXPECT_EQ(graphics({.name = "Integers", .vert = "", .frag = frag, .colors = {Fmt::R32_UINT}, .blend = Blend::ALPHA}), "R32_UINT cannot be blended");
    EXPECT_EQ(graphics({.name = "No depth", .vert = "", .frag = frag, .colors = {Fmt::RGBA8}, .depth = Fmt::RGBA8}), "RGBA8 cannot have depth");
    EXPECT_EQ(graphics({.name = "Constant", .vert = "", .frag = frag, .constants = {{"QUALITY", 1}}, .colors = {Fmt::RGBA8}}),
              "there is no constant \"QUALITY\"");
}

// Nothing is drawn with it, and everything else goes on.
TEST(Pipelines, ABrokenOneIsLeftOut) {
    const GraphicsCI good{.name = "Good", .vert = "shaders/corners.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA16F}};
    auto broken = good;
    broken.name = "Broken";
    broken.frag = "shaders/nowhere.frag";
    const Canvas canvas{{2, 1}};
    canvas.draw([&](Commands& cmd) {
        const auto corners = Gpu::i().frame().alloc<Corner>(12);
        std::ranges::copy(quad({-1, -1}, {0, 1}, {1, 0, 0, 1}), corners.cpu);
        std::ranges::copy(quad({0, -1}, {1, 1}, {0, 1, 0, 1}), corners.cpu + 6);
        cmd.bind(Pipelines::i().add<CornersPC>(broken), {.corners = corners.gpu});
        cmd.draw(12);
        cmd.drawIndirect(corners.buffer, corners.offset, 1);  // Whatever is in there
        cmd.bind(Pipelines::i().add<CornersPC>(good), {.corners = corners.gpu});
        cmd.draw(6);
    });
    EXPECT_EQ(canvas.pixels(), (std::vector<vec4f>{{1, 0, 0, 1}, {0, 0, 0, 0}}));
}

// Like all other files of mods: the highest one counts, and a broken one counts as if it was not there.
TEST(Pipelines, AModReplacesAShaderButCannotBreakIt) {
    const CompilerOn off{false};
    const Canvas canvas{{1, 1}};
    const auto drawn_by = [&](const std::string& name) {
        const auto pipeline =
            Pipelines::i().add<CornersPC>(GraphicsCI{.name = name, .vert = "shaders/corners.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA16F}});
        canvas.draw([&](Commands& cmd) {
            const auto corners = Gpu::i().frame().alloc<Corner>(6);
            std::ranges::copy(quad({-1, -1}, {1, 1}, {0, 1, 0, 1}), corners.cpu);
            EXPECT_EQ(pipeline.waitReady(), Result::OK);
            cmd.bind(pipeline, {.corners = corners.gpu});
            cmd.draw(6);
        });
        return canvas.pixel({0, 0});
    };
    constexpr vec4f RED{1, 0, 0, 1};
    constexpr vec4f GREEN{0, 1, 0, 1};
    const auto error = [](const std::string& name) {
        return errorOf(
            Pipelines::i().add<CornersPC>(GraphicsCI{.name = name, .vert = "shaders/corners.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA16F}}));
    };
    EXPECT_EQ(drawn_by("Without a mod"), GREEN);
    {
        const ModFiles mod{{{"shaders/color.frag.spv", compiled("shaders/red.frag")}}};
        EXPECT_EQ(drawn_by("Good mod"), RED);
        EXPECT_EQ(error("Good mod"), "");
    }
    {
        const ModFiles mod{{{"shaders/color.frag.spv", compiled("shaders/probe.comp")}}};
        EXPECT_EQ(drawn_by("Bad mod"), GREEN);
        EXPECT_EQ(error("Bad mod"), "mods/bob/shaders/color.frag.spv is no fragment shader");
    }
    {
        const ModFiles mod{{{"shaders/color.frag", "#version 460"}}};
        EXPECT_EQ(drawn_by("Lazy mod"), GREEN);
        EXPECT_TRUE(error("Lazy mod").starts_with("mods/bob/shaders/color.frag is not compiled")) << error("Lazy mod");
    }
}

TEST(Pipelines, AModWhoseShaderIsTooOldCannotBreakIt) {
    const CompilerOn off{false};
    const ModFiles mod{{{"shaders/constants.comp.spv", compiled("shaders/nothing.comp")}}};
    const auto pipeline = Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Old mod", .shader = "shaders/constants.comp", .constants = {{"QUALITY", 7}}});
    EXPECT_EQ(errorOf(pipeline),
              "there is no constant \"QUALITY\"; no shader of it has push constants, but mle::ConstantsPC is for them; "
              "mods/bob/shaders/constants.comp.spv is not used because of that");
    EXPECT_EQ(run(pipeline, {1, 1}).values.x, 7);
}

TEST(Pipelines, ConstantsHaveTheirValues) {
    auto& pipelines = Pipelines::i();
    const ComputeCI ci{.name = "Constants", .shader = "shaders/constants.comp"};
    const auto standard = run(pipelines.add<ConstantsPC>(ci), {16, 3});
    EXPECT_EQ(standard.values, vec4f(1, 2, 0.5F, 0));
    EXPECT_EQ(standard.groups, (std::vector<u32>{4 * 2, 4}));

    auto other = ci;
    other.constants = {{"QUALITY", -3}, {"COUNT", 4'000'000}, {"SCALE", 0.75}, {"FANCY", true}, {"GROUP", 16}};
    const auto changed = run(pipelines.add<ConstantsPC>(other), {17, 2});
    EXPECT_EQ(changed.values, vec4f(-3, 4'000'000, 0.75F, 1));
    EXPECT_EQ(changed.groups, (std::vector<u32>{2 * 1, 16})) << "The size of a group is a constant too.";
}

TEST(Pipelines, FourThreadsWantTheSameOnes) {
    constexpr usize THREADS = 4;
    constexpr usize COUNT = 12;
    std::array<std::vector<ComputePipeline<ConstantsPC>>, THREADS> pipelines;
    std::latch start{THREADS};
    {
        std::array<std::jthread, THREADS> threads;
        for (auto& mine : pipelines) {
            threads.at(&mine - pipelines.data()) = std::jthread([&] {
                start.arrive_and_wait();
                for (usize i = 0; i < COUNT; ++i) {
                    mine.push_back(
                        Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Many", .shader = "shaders/constants.comp", .constants = {{"QUALITY", as<f64>(i)}}}));
                }
            });
        }
    }
    std::set<const detail::Pipeline*> all;
    for (usize i = 0; i < COUNT; ++i) {
        for (const auto& mine : pipelines) {
            EXPECT_EQ(mine[i].pipeline_, pipelines[0][i].pipeline_);
        }
        all.insert(pipelines[0][i].pipeline_);
        EXPECT_EQ(run(pipelines[i % THREADS][i], {1, 1}).values.x, i);
    }
    EXPECT_EQ(all.size(), COUNT);
}

TEST(Pipelines, WhoeverNeedsOneTooEarlyWaits) {
    std::latch done{1};
    std::vector<JobHnd> blocks(std::thread::hardware_concurrency());
    for (auto& block : blocks) {
        block = Jobs::i().run({.name = "Block"}, [&] { done.wait(); });
    }
    const auto pipeline = Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Late", .shader = "shaders/constants.comp", .constants = {{"QUALITY", 77}}});
    EXPECT_FALSE(pipeline.ready());
    const Log log;
    EXPECT_EQ(run(pipeline, {1, 1}).values.x, 77);
    EXPECT_TRUE(pipeline.ready());
    EXPECT_TRUE(log.text().contains("Pipeline 'Late' was needed before it was compiled")) << log.text();
    const usize length = log.text().size();
    EXPECT_EQ(run(pipeline, {1, 1}).values.x, 77);
    EXPECT_EQ(log.text().size(), length) << "Only once";
    done.count_down();
    for (const auto& block : blocks) {
        Jobs::i().wait(block);
    }
}

TEST(Pipelines, TheEngineStopsWhileTheyAreCompiled) {
    const WithoutGpu stopped;
    for (u32 i = 0; i < 5; ++i) {
        const ServiceScope<Gpu> gpu{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
        const ServiceScope<Pipelines> pipelines;
        for (u32 j = 0; j < 100; ++j) {
            (void)Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Never used", .shader = "shaders/constants.comp", .constants = {{"QUALITY", j}}});
        }
        if (i > 0) {
            runFrame([](GpuFrame&) {});
        }
    }
}

// A mod can contain any file. Whatever is in there, reading it does not go beyond its end.
TEST(Pipelines, AnyFileCanBeReadAsAShader) {
    const auto good = unwrap(Files::i().read("shaders/everything.comp"));
    ASSERT_TRUE(Shader::read(good).has_value());
    for (usize size = 0; size < good.size(); ++size) {
        const std::vector<u8> part(good.begin(), good.begin() + as<isize>(size));
        EXPECT_FALSE(Shader::read(part).has_value()) << size << " of " << good.size() << " bytes";
    }
    const auto random = testBytes(1, 40'000);
    for (usize i = 0; i + 8 <= random.size(); i += 8) {
        auto damaged = good;
        for (usize j = 0; j < 8; j += 4) {
            damaged[(u32{random[i + j]} | (u32{random[i + j + 1]} << 8U)) % good.size()] = random[i + j + 2];
        }
        (void)Shader::read(damaged);
    }
}
