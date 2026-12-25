#include <algorithm>
#include <atomic>
#include <functional>
#include <iterator>
#include <latch>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "GpuTest.h"
#include "World.h"

namespace {
const std::string START = R"(#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "shaders/test.h"
)";

/// A compute shader that gives a value. `more` comes before it and begins in line 5.
std::string giving(std::string_view value, std::string_view more = "") {
    return fmt::format("{}{}\nMLE_PUSH(ConstantsPC, pc)\nlayout(local_size_x = 1) in;\nvoid main() {{ pc.values.data[0] = vec4({}); }}\n", START, more, value);
}
/// The same, compiled
std::string compiledGiving(std::string_view value) {
    const auto bytes = Pipelines::i().compiler().compile("made.comp", giving(value)).value();
    return {bytes.begin(), bytes.end()};
}

ComputePipeline<ConstantsPC> pipelineOf(const std::string& shader, const std::string& name = "Reloaded") {
    const auto ret = Pipelines::i().add<ConstantsPC>(ComputeCI{.name = name, .shader = shader});
    std::ignore = ret.waitReady();
    return ret;
}

void dispatch(Commands& cmd, const ComputePipeline<ConstantsPC>& pipeline, const Buffer& to, u64 offset = 0) {
    cmd.bind(pipeline, {.values = to.address() + offset, .groups = 0});
    cmd.dispatch({1, 1, 1});
}
BufferHnd values(usize count) {
    auto ret = unwrap(Gpu::i().upload(BufferCI{.name = "Values"}, Bytes(count * sizeof(vec4f))));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    return ret;
}
/// What its shader gives in the next frame, or 0 when nothing can run
f32 valueOf(const ComputePipeline<ConstantsPC>& pipeline) {
    const auto to = values(1);
    runFrame([&](GpuFrame& frame) {
        Commands cmd{frame.cmd()};
        dispatch(cmd, pipeline, *to);
    });
    return readValues<vec4f>(*to).front().x;
}

std::string errors() {
    return fmt::format("{}", fmt::join(Pipelines::i().errors(), "\n"));
}

/// The driver stops in the middle of one of the next compute pipelines until goOn(). It is the driver of before when nobody compiles any more.
class SlowDriver final {
  public:
    MLE_NO_COPY_MOVE(SlowDriver)
    explicit SlowDriver(u32 slow_one = 0) :
        slow_one_(slow_one) {
        driver_ = this;
        real_ = std::exchange(VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateComputePipelines, [](auto... args) {
            if (driver_->calls_++ == driver_->slow_one_) {
                driver_->stopped_.count_down();
                driver_->go_.wait();
            }
            return driver_->real_(args...);
        });
    }
    ~SlowDriver() {
        waitForPipelines();
        VULKAN_HPP_DEFAULT_DISPATCHER.vkCreateComputePipelines = real_;
    }

    void waitUntilItStops() const { stopped_.wait(); }
    void goOn() { go_.count_down(); }
    /// How many it has compiled
    [[nodiscard]] u32 calls() const { return calls_; }

  private:
    static inline SlowDriver* driver_ = nullptr;

    const u32 slow_one_;
    PFN_vkCreateComputePipelines real_ = nullptr;
    std::atomic<u32> calls_ = 0;
    std::latch stopped_{1};
    std::latch go_{1};
};

class Reload : public ::testing::Test {
  protected:
    /// Tells everybody about the changes, and waits until all of them are compiled.
    void update() const {
        mod_.tell();
        waitForPipelines();
    }

  private:
    struct Fresh {
        Fresh() { restartPipelines(); }
        ~Fresh() { restartPipelines(); }
    };
    const Fresh fresh_;  // Pipelines of other tests would be compiled again too, and some have errors.
    const CompilerOn on_{true};

  protected:
    ModFiles mod_;
};
}  // namespace

TEST_F(Reload, ABrokenShaderKeepsTheOldPictureUntilItIsRepaired) {
    const auto frag = [](std::string_view color) {
        return fmt::format("#version 460\nlayout(location = 0) out vec4 color;\nvoid main() {{ color = {}; }}\n", color);
    };
    const Canvas canvas{{1, 1}};
    const auto picture = [&] {
        canvas.draw([](Commands& cmd) {
            const auto pipeline = Pipelines::i().add<CornersPC>(
                GraphicsCI{.name = "Changing", .vert = "shaders/corners.vert", .frag = "reload/color.frag", .colors = {Fmt::RGBA16F}});
            std::ignore = pipeline.waitReady();
            const auto corners = Gpu::i().frame().alloc<Corner>(6);
            std::ranges::copy(quad({-1, -1}, {1, 1}, {}), corners.cpu);
            cmd.bind(pipeline, {.corners = corners.gpu});
            cmd.draw(6);
        });
        return canvas.pixel({0, 0});
    };
    mod_.write("reload/color.frag", frag("vec4(1)"));
    update();
    EXPECT_EQ(picture(), vec4f{1});

    mod_.write("reload/color.frag", frag("vec4(2)"));
    update();
    EXPECT_EQ(picture(), vec4f{2});
    EXPECT_EQ(errors(), "");
    for (const std::string typo : {"tow", "tree"}) {
        mod_.write("reload/color.frag", frag("vec4(" + typo + ")"));
        const Log log;
        update();
        EXPECT_EQ(picture(), vec4f{2});
        const auto text = fmt::format("Pipeline 'Changing': mods/bob/reload/color.frag:3: '{}' : undeclared identifier", typo);
        EXPECT_EQ(errors(), text);
        EXPECT_TRUE(log.text().contains(text)) << log.text();
    }
    mod_.write("reload/color.frag", frag("vec4(3)"));
    update();
    EXPECT_EQ(picture(), vec4f{3});
    EXPECT_EQ(errors(), "");
}

TEST_F(Reload, OnlyAFileThatIsIncludedChanges) {
    // The shader includes one file, and that one the other.
    mod_.write("reload/inner.glsl", "#define VALUE 1\n");
    mod_.write("reload/outer.glsl", "  #  include \"reload/inner.glsl\"\n");
    mod_.write("reload/include.comp", giving("VALUE", "#include \"reload/outer.glsl\""));
    mod_.write("reload/other.comp", giving("5"));
    mod_.tell();
    const auto pipeline = pipelineOf("reload/include.comp");
    const auto other = pipelineOf("reload/other.comp");
    EXPECT_EQ(valueOf(pipeline), 1);
    const auto* const code = other.pipeline_->code.load();

    mod_.write("reload/inner.glsl", "#define VALUE 2\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    mod_.write("reload/inner.glsl", "#define VALUE nothing\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    EXPECT_EQ(errors(), "Pipeline 'Reloaded': mods/bob/reload/include.comp:8: 'nothing' : undeclared identifier");
    mod_.remove("reload/inner.glsl");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    EXPECT_TRUE(errors().contains("mods/bob/reload/outer.glsl:1: '#include' : Could not process include directive")) << errors();
    mod_.write("reload/inner.glsl", "#define VALUE 3\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 3);
    EXPECT_EQ(errors(), "");
    EXPECT_EQ(other.pipeline_->code.load(), code) << "Nobody has touched this one.";
}

// Files can also come after the first try.
TEST_F(Reload, AFileNextToTheOneThatIncludesItChanges) {
    mod_.write("reload/inner.glsl", "#define VALUE 1\n");
    mod_.write("reload/deep/outer.glsl", "#include \"../inner.glsl\"\n");
    mod_.write("reload/next.comp", giving("VALUE", "#include \"deep/outer.glsl\""));
    mod_.tell();
    const auto pipeline = pipelineOf("reload/next.comp");
    EXPECT_EQ(valueOf(pipeline), 1) << errors();
    mod_.write("reload/inner.glsl", "#define VALUE 2\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    mod_.write("reload/deep/outer.glsl", "#define VALUE 3\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 3);
}

TEST_F(Reload, AFileThatWasMissing) {
    const auto pipeline = pipelineOf("reload/late.comp");
    EXPECT_FALSE(pipeline.ready());
    EXPECT_EQ(valueOf(pipeline), 0);
    mod_.write("reload/late.comp", giving("VALUE", "#include \"reload/later.glsl\""));
    update();
    EXPECT_FALSE(pipeline.ready());
    mod_.write("reload/later.glsl", "#define VALUE 4\n");
    update();
    EXPECT_TRUE(pipeline.ready());
    EXPECT_EQ(valueOf(pipeline), 4);
}

// A shader can want more than the program gives before it is built again.
TEST_F(Reload, WhatDoesNotFitToTheProgramWaits) {
    mod_.write("reload/fields.comp", giving("1"));
    mod_.tell();
    const auto pipeline = pipelineOf("reload/fields.comp");
    auto other = giving("2", "struct MorePC { ColorPtr values; U32Ptr groups; float more; };");
    other.replace(other.find("(ConstantsPC"), 12, "(MorePC");
    mod_.write("reload/fields.comp", other);
    update();
    EXPECT_EQ(valueOf(pipeline), 1);
    EXPECT_EQ(errors(), "Pipeline 'Reloaded': mods/bob/reload/fields.comp has 20 bytes of push constants, but mle::ConstantsPC has 16");
}

TEST_F(Reload, TheNewerOneOfASourceAndItsCompiledFormCounts) {
    mod_.write("reload/two.comp", giving("1"));
    mod_.write("reload/two.comp.spv", compiledGiving("2"));
    mod_.tell();
    const auto pipeline = pipelineOf("reload/two.comp");
    EXPECT_EQ(valueOf(pipeline), 2);
    mod_.write("reload/two.comp", giving("3"));
    update();
    EXPECT_EQ(valueOf(pipeline), 3);
    mod_.write("reload/two.comp.spv", compiledGiving("4"));  // Now it was built.
    update();
    EXPECT_EQ(valueOf(pipeline), 4);
    mod_.remove("reload/two.comp.spv");
    update();
    EXPECT_EQ(valueOf(pipeline), 3);

    // The compiled form is older than what runs, so it does not stand in for a mistake.
    mod_.write("reload/two.comp.spv", compiledGiving("6"));
    mod_.write("reload/two.comp", giving("7"));
    update();
    EXPECT_EQ(valueOf(pipeline), 7);
    mod_.write("reload/two.comp", giving("nothing"));
    update();
    EXPECT_EQ(valueOf(pipeline), 7);

    // At a start with a source that is broken since the last build, there is nothing better than the old compiled form.
    mod_.write("reload/start.comp.spv", compiledGiving("5"));
    mod_.write("reload/start.comp", giving("nothing"));
    mod_.tell();
    EXPECT_EQ(valueOf(pipelineOf("reload/start.comp", "Start")), 5);
    EXPECT_TRUE(errors().contains("Pipeline 'Start': mods/bob/reload/start.comp:8: 'nothing'")) << errors();
}

TEST_F(Reload, ANewerSourceInALowerModDoesNotCount) {
    mod_.write("reload/both.comp.spv", compiledGiving("2"));
    const ModFiles lower{{{"reload/both.comp", giving("1")}}, "ann"};
    EXPECT_EQ(valueOf(pipelineOf("reload/both.comp")), 2);
}

// Like on the computer of a player with a mod, or of a developer who has only built the game.
TEST_F(Reload, WithoutACompilerOnlyCompiledFilesCount) {
    mod_.write("reload/built.comp.spv", compiledGiving("1"));
    mod_.write("reload/built.comp", giving("9"));
    const auto change = [this](std::string_view value) {
        mod_.write("reload/built.comp.spv", compiledGiving(value));
        mod_.write("reload/built.comp", giving("9"));
    };
    {
        const CompilerOn off{false};
        mod_.tell();
        const auto pipeline = pipelineOf("reload/built.comp");
        EXPECT_EQ(valueOf(pipeline), 1);
        change("2");
        update();
        EXPECT_EQ(valueOf(pipeline), 2);
        EXPECT_EQ(errors(), "");
        mod_.remove("reload/built.comp");
        mod_.remove("reload/built.comp.spv");
        update();
        EXPECT_EQ(valueOf(pipeline), 2) << "As long as there is no other one, it stays.";
    }
    change("3");
    Pipelines::i().compiler().program_ = "/nowhere/glslang";
    mod_.tell();
    EXPECT_EQ(valueOf(pipelineOf("reload/built.comp", "Built")), 3);
    EXPECT_TRUE(errors().contains("changed shaders cannot be compiled, because /nowhere/glslang does not start")) << errors();
}

TEST_F(Reload, TheCompilerIsTurnedOnWhileTheGameRuns) {
    mod_.write("reload/value.glsl", "#define VALUE 1\n");
    mod_.write("reload/on.comp", giving("VALUE", "#include \"reload/value.glsl\""));
    mod_.write("reload/on.comp.spv", compiledGiving("1"));
    ComputePipeline<ConstantsPC> pipeline;
    {
        const CompilerOn off{false};
        mod_.tell();
        pipeline = pipelineOf("reload/on.comp");
        EXPECT_EQ(valueOf(pipeline), 1);
    }
    mod_.write("reload/value.glsl", "#define VALUE 2\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
}

// The program still writes the structs that it was built with.
TEST_F(Reload, AHeaderForCppChanges) {
    mod_.write("reload/shape.h", "const float VALUE = 1;\n");
    mod_.write("reload/shape.comp", giving("VALUE", "#include \"reload/shape.h\""));
    mod_.tell();
    const auto pipeline = pipelineOf("reload/shape.comp");
    EXPECT_EQ(valueOf(pipeline), 1);

    mod_.write("reload/shape.h", "const float VALUE = 2;\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 1);
    const std::string error = "mods/bob/reload/shape.h has changed, and C++ uses it too: the program has to be built and started again";
    EXPECT_EQ(errors(), "Pipeline 'Reloaded': " + error);
    mod_.write("reload/shape.comp.spv", compiledGiving("2"));
    update();
    EXPECT_EQ(valueOf(pipeline), 1) << "The build is done, but this is still the old program.";
    EXPECT_FALSE(pipelineOf("reload/shape.comp", "Later").ready());

    mod_.write("reload/shape.h", "const float VALUE = 1;\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 1);
    EXPECT_EQ(errors(), "");
}

TEST_F(Reload, ABrokenModDoesNotKeepOldShadersBelowIt) {
    ModFiles below{{{"reload/below.comp", giving("1")}}, "ann"};
    mod_.write("reload/below.comp", giving("nothing"));
    mod_.tell();
    const auto pipeline = pipelineOf("reload/below.comp");
    EXPECT_EQ(valueOf(pipeline), 1);
    const auto error = errors();
    EXPECT_TRUE(error.contains("mods/bob/reload/below.comp:8: 'nothing'")) << error;
    below.write("reload/below.comp", giving("2"));
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    EXPECT_EQ(errors(), error);
}

TEST_F(Reload, AModComesAndGoes) {
    const auto pipeline = Pipelines::i().add<ProbePC>(ComputeCI{.name = "Probe", .shader = "shaders/probe.comp"});
    ASSERT_EQ(pipeline.waitReady(), Result::OK);
    const auto image = halfImage({.name = "Image", .extent = {1, 1}}, [](u32, u32, u32, u32) { return vec4f{5}; });
    const std::vector<Probe> probes{{.image = image->tex(), .how = READ_PIXEL, .smp = 0, .mip = 0, .at = {}}};
    EXPECT_EQ(probe(probes).front(), vec4f{5});
    mod_.write("shaders/probe.comp", START + "MLE_PUSH(ProbePC, pc)\nlayout(local_size_x = 1) in;\nvoid main() { pc.results.data[0] = vec4(6); }\n");
    update();
    EXPECT_EQ(probe(probes).front(), vec4f{6});
    mod_.remove("shaders/probe.comp");
    update();
    EXPECT_EQ(probe(probes).front(), vec4f{5});
}

// The driver still compiles the old one when the file changes.
TEST_F(Reload, AFileChangesWhileItIsCompiled) {
    mod_.write("reload/slow.comp", giving("1"));
    update();
    SlowDriver driver;
    const auto pipeline = Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Slow", .shader = "reload/slow.comp"});
    driver.waitUntilItStops();
    mod_.write("reload/slow.comp", giving("2"));
    mod_.tell();
    driver.goOn();
    waitForPipelines();
    EXPECT_EQ(valueOf(pipeline), 2);
}

// Somebody saves a script while everything is loading.
TEST_F(Reload, AnotherFileChangesWhileItIsCompiled) {
    SlowDriver driver;
    (void)Pipelines::i().add<ConstantsPC>(ComputeCI{.name = "Slow", .shader = "shaders/constants.comp"});
    driver.waitUntilItStops();
    Pipelines::i().reload({"enemies/wolf.lua"});
    driver.goOn();
    waitForPipelines();
    const Log log;
    runFrame([](GpuFrame&) {});
    EXPECT_EQ(log.text(), "") << "Nothing is new.";
    EXPECT_EQ(driver.calls(), 1U);
}

namespace {
/// Two shaders that belong together, for example because one reads the structs that the other one writes: VALUE, and 10 more.
class ReloadTwo : public Reload {
  protected:
    ReloadTwo() {
        change(1);
        mod_.write("reload/a.comp", giving("VALUE", "#include \"reload/value.glsl\""));
        mod_.write("reload/b.comp", giving("VALUE + 10", "#include \"reload/value.glsl\""));
        mod_.tell();
        a_ = pipelineOf("reload/a.comp", "A");
        b_ = pipelineOf("reload/b.comp", "B");
    }
    void change(u32 value) { mod_.write("reload/value.glsl", fmt::format("#define VALUE {}\n", value)); }

    /// One frame with both. between() runs after the first one.
    void frame(const std::function<void()>& between = [] {}, std::span<const vk::SemaphoreSubmitInfo> wait = {}) {
        const auto record = [&](GpuFrame& frame) {
            Commands cmd{frame.cmd()};
            dispatch(cmd, a_, *seen_, used_++ * sizeof(vec4f));
            between();
            dispatch(cmd, b_, *seen_, used_++ * sizeof(vec4f));
        };
        runFrame(record, wait);
    }
    /// What both have given in all frames until now
    [[nodiscard]] std::vector<f32> seen() const {
        std::vector<f32> ret;
        std::ranges::transform(readValues<vec4f>(*seen_), std::back_inserter(ret), &vec4f::x);
        return ret;
    }

    ComputePipeline<ConstantsPC> a_;
    ComputePipeline<ConstantsPC> b_;

  private:
    const BufferHnd seen_ = values(4);
    u64 used_ = 0;
};
}  // namespace

// The card still has frames with the old ones.
TEST_F(ReloadTwo, BothAreNewInTheSameFrame) {
    Brake brake;
    const auto stop = brake.wait();
    const auto change_both = [&] {
        change(2);
        update();
    };
    frame(change_both, {&stop, 1});
    frame([] {}, {&stop, 1});
    brake.release();
    EXPECT_EQ(seen(), (std::vector<f32>{1, 11, 2, 12}));
}

// The first change waits for a frame, and only one half of the second one is compiled.
TEST_F(ReloadTwo, TwoChangesDoNotMix) {
    change(2);
    update();
    SlowDriver driver{1};
    change(3);
    mod_.tell();
    while (!a_.pipeline_->last_job.done() && !b_.pipeline_->last_job.done()) {
        std::this_thread::yield();
    }
    frame();
    driver.goOn();
    waitForPipelines();
    frame();
    EXPECT_EQ(seen(), (std::vector<f32>{1, 11, 3, 13}));
}

// Like a material: the program writes a shader that includes a file of the game.
TEST_F(Reload, AShaderCanBeATextOfTheProgram) {
    const auto text = [](std::string_view file) { return giving("VALUE", fmt::format("#include \"{}\"", file)); };
    mod_.write("reload/goblin.glsl", "#define VALUE 1\n");
    mod_.tell();
    Pipelines::i().setText("materials/goblin.comp", text("reload/goblin.glsl"));
    const auto pipeline = pipelineOf("materials/goblin.comp");
    EXPECT_EQ(valueOf(pipeline), 1);
    mod_.write("reload/goblin.glsl", "#define VALUE 2\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    mod_.write("reload/goblin.glsl", "#define VALUE nothing\n");
    update();
    EXPECT_EQ(valueOf(pipeline), 2);
    EXPECT_EQ(errors(), "Pipeline 'Reloaded': materials/goblin.comp:8: 'nothing' : undeclared identifier");

    mod_.write("reload/orc.glsl", "#define VALUE 3\n");
    mod_.tell();
    Pipelines::i().setText("materials/goblin.comp", text("reload/orc.glsl"));
    waitForPipelines();
    EXPECT_EQ(valueOf(pipeline), 3);
    EXPECT_EQ(errors(), "");

    // A player only has what the build has made of it.
    const CompilerOn off{false};
    mod_.write("materials/goblin.comp.spv", compiledGiving("4"));
    update();
    EXPECT_EQ(valueOf(pipeline), 4);
}

TEST_F(Reload, OneMistakeInManyPipelinesIsOneMessage) {
    mod_.write("reload/shared.glsl", "float nothing() { return nowhere; }\n");
    for (u32 i = 0; i < 3; ++i) {
        mod_.write(fmt::format("reload/many{}.comp", i), giving("1", "#include \"reload/shared.glsl\""));
    }
    mod_.tell();
    const Log log;
    for (u32 i = 0; i < 3; ++i) {
        (void)pipelineOf(fmt::format("reload/many{}.comp", i), "Many");
    }
    const std::string text = "Pipeline 'Many': mods/bob/reload/shared.glsl:1: 'nowhere' : undeclared identifier";
    EXPECT_EQ(errors(), text);
    const auto lines = log.text();
    EXPECT_NE(lines.find(text), std::string::npos) << lines;
    EXPECT_EQ(lines.find(text), lines.rfind(text)) << lines;
}

// Files change faster than they are compiled, while four threads want more and more pipelines with them.
TEST_F(Reload, ManyChangesWhileFramesRunAndThreadsAdd) {
    constexpr u32 CHANGES = 12;
    constexpr u32 THREADS = 4;
    const auto write = [this](u32 i) {
        mod_.write("reload/fast.glsl", i % 4 == 3 ? "#define VALUE nothing\n" : fmt::format("#define VALUE {}\n", i));
        mod_.tell();
    };
    mod_.write("reload/fast.comp", giving("VALUE + QUALITY * 100", "#include \"reload/fast.glsl\"\nlayout(constant_id = 0) const int QUALITY = 0;"));
    write(0);
    std::atomic<bool> stop = false;
    std::vector<ComputePipeline<ConstantsPC>> all(THREADS);
    std::vector<std::jthread> threads;
    threads.reserve(THREADS);
    for (u32 thread = 0; thread < THREADS; ++thread) {
        threads.emplace_back([&, thread] {
            for (u32 i = 0; !stop; i = (i + 1) % 5) {
                all[thread] = Pipelines::i().add<ConstantsPC>(
                    ComputeCI{.name = fmt::format("Fast {}", i), .shader = "reload/fast.comp", .constants = {{"QUALITY", (i * THREADS) + thread + 1}}});
                std::ignore = all[thread].waitReady();
                (void)Pipelines::i().errors();
            }
        });
    }
    const auto pipeline = pipelineOf("reload/fast.comp");
    const auto to = values(1);
    for (u32 i = 1; i <= CHANGES; ++i) {
        write(i);
        for (u32 frame = 0; frame < 5; ++frame) {
            runFrame([&](GpuFrame& open) {
                Commands cmd{open.cmd()};
                barrier(cmd.vk());
                dispatch(cmd, pipeline, *to);
            });
        }
    }
    stop = true;
    threads.clear();
    waitForPipelines();
    EXPECT_EQ(errors(), "");
    EXPECT_EQ(valueOf(pipeline), CHANGES);
    for (const auto& other : all) {
        EXPECT_EQ(valueOf(other), CHANGES + (100 * std::get<ComputeCI>(other.pipeline_->ci).constants.at("QUALITY")));
    }
}

TEST_F(Reload, TheEngineStopsInTheMiddleOfIt) {
    const WithoutGpu stopped;
    for (const bool is_compiled : {false, true}) {
        const ServiceScope<Gpu> gpu{Gpu::CI{.headless = true, .validation = Validation::REQUIRED}};
        {
            const ServiceScope<Pipelines> pipelines;
            const CompilerOn on{true};
            mod_.write("reload/stop.comp", giving("1"));
            mod_.tell();
            (void)pipelineOf("reload/stop.comp");
            mod_.write("reload/stop.comp", giving("2"));
            mod_.tell();
            if (is_compiled) {
                waitForPipelines();  // The new one is ready, but no frame has taken it.
            }
        }
        runFrame([](GpuFrame&) {});
    }
}
