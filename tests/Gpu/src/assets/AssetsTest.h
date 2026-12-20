#pragma once

#include <algorithm>
#include <functional>
#include <latch>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../GpuTest.h"
#include "Glb.h"
#include "World.h"
#include "mle/assets/Assets.h"
#include "shaders/models.h"

/// Assets for one test, and files of a game that the test writes. The thread of the tests is the render thread, and for a moment the main one.
class AssetsTest : public ::testing::Test {
  protected:
    AssetsTest() { EXPECT_EQ(Assets::i().memory_setting_.set(0), Result::OK); }  // Settings stay from one test to the next.
    template <typename F>
    static auto onMain(F&& f) {
        struct Main {
            Main() { threads::setCurrent(ThreadRole::MAIN, "main"); }
            ~Main() { threads::setCurrent(ThreadRole::RENDER, "main"); }
        };
        const Main scope;
        return std::forward<F>(f)();
    }

    /// A picture and then an update, like a game whose threads take turns
    static void frame(const std::function<void(GpuFrame&)>& record = [](GpuFrame&) {}) {
        runFrame([&](GpuFrame& gpu_frame) {
            Assets::i().beginDrawing();
            record(gpu_frame);
        });
        onMain([] { Assets::i().beginFrame(); });
    }

    /// Until all jobs of Assets are done, and what they have sent has arrived. No thread shows it yet.
    static void waitForJobs() {
        Assets::i().jobs_.wait();
        EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    }
    /// Frames until nothing is loading any more
    static void settle() {
        const auto is_busy = [&assets = Assets::i()] {
            const std::scoped_lock lock{assets.mutex_};
            return !assets.queue_.empty() || assets.loading_ > 0 || !assets.arriving_.empty() || !assets.for_main_.empty() || !assets.no_room_.empty();
        };
        do {
            waitForJobs();
            frame();
        } while (is_busy());
    }

    /// Bytes on the card, when everything is gone that somebody has thrown away
    static u64 usedOnCard() {
        for (u32 i = 0; i < FRAMES_IN_FLIGHT; ++i) {  // The first one that wants memory gets some for good.
            runFrame([](GpuFrame& gpu_frame) { std::ignore = gpu_frame.alloc<u32>(); });
        }
        runFrames();
        runFrames();  // First the places of models go, and then the buffer around them.
        return Gpu::i().memory().used;
    }

    /// Everything that is written shows up in Files with tell().
    void write(const std::string& name, const Bytes& cooked) { files_.write(name + ".cooked", {rAs<const char*>(cooked.data()), cooked.size()}); }
    /// Returns what is in the cooked file.
    Cooked write(const std::string& name, const Sources& sources) {
        Cooked ret{sources.cook(name)};
        write(name, ret.bytes);
        return ret;
    }
    Cooked writeModel(const std::string& name, const Glb& glb) { return write(name, Sources{.files = {{name, glb.bytes()}}}); }
    /// A picture without compression, so its pixels are exactly these.
    Cooked writePicture(const std::string& name, vec2u size, const std::function<vec4u8(vec2u)>& pixel, std::string_view settings = R"(format = "rgba8")") {
        std::vector<vec4u8> pixels(usize{size.x} * size.y);
        for (u32 i = 0; i < pixels.size(); ++i) {
            pixels[i] = pixel({i % size.x, i / size.x});
        }
        Sources sources{.files = {{name, png(size, pixels)}}};
        sources.write(name + ".lua", fmt::format("return {{ {} }}", settings));
        return write(name, sources);
    }
    Cooked writePicture(const std::string& name, vec4u8 color, vec2u size = {16, 16}) {
        return writePicture(name, size, [&](vec2u) { return color; });
    }
    void tell() const { files_.tell(); }
    /// A file that nobody has cooked
    void writeRaw(const std::string& name, const Bytes& content) { files_.write(name, {rAs<const char*>(content.data()), content.size()}); }
    void writeRaw(const std::string& name, vec4u8 color, vec2u size = {16, 16}) {
        writeRaw(name, png(size, std::vector<vec4u8>(usize{size.x} * size.y, color)));
    }

    /// What a shader sees in the middle of a picture in the next frame. Assets have no other frame than this one.
    static vec4u8 colorOf(const TextureHnd& texture) {
        const auto pipeline = Pipelines::i().add<ProbePC>(ComputeCI{.name = "Probe", .shader = "shaders/probe.comp"});
        const auto result = unwrap(Gpu::i().create(BufferCI{.name = "Color", .size = sizeof(vec4f)}));
        frame([&](GpuFrame& gpu_frame) {
            const auto probe = gpu_frame.alloc<Probe>();
            *probe.cpu = {.image = texture->tex(), .how = READ_2D, .smp = NEAREST_CLAMP, .mip = 0, .at = {0.45F, 0.45F, 0, 0}};
            Commands cmd{gpu_frame.cmd()};
            cmd.bind(pipeline, {.probes = probe.gpu, .results = result->address(), .first = 0, .count = 1});
            cmd.dispatch({1, 1, 1});
        });
        return toBytes(readValues<vec4f>(*result).front());
    }
    static vec4u8 toBytes(const vec4f& linear) { return vec4u8{glm::round(vec4f{Color{linear}.toSRGB()} * 255.0F)}; }

    /// What a shader finds in a material in the next frame. `get` runs in that frame.
    static SeenMaterial seen(const std::function<const Material&()>& get) {
        const auto pipeline = Pipelines::i().add<MaterialPC>(ComputeCI{.name = "Material", .shader = "shaders/material.comp"});
        const auto result = unwrap(Gpu::i().create(BufferCI{.name = "Seen", .size = sizeof(SeenMaterial)}));
        frame([&](GpuFrame& gpu_frame) {
            Commands cmd{gpu_frame.cmd()};
            cmd.bind(pipeline, {.materials = Assets::i().materials(), .seen = result->address(), .index = get().index(), .pad = 0});
            cmd.dispatch({1, 1, 1});
        });
        return readValues<SeenMaterial>(*result).front();
    }
    static SeenMaterial seen(const MaterialHnd& material) {
        return seen([&]() -> const Material& { return *material; });
    }
    static vec4u8 colorOf(const MaterialHnd& material) { return toBytes(seen(material).color); }

    ModFiles files_;
    std::optional<ServiceScope<Assets>> assets_{std::in_place};
};

/// Keeps all workers busy, so a test can fill the queue behind them.
class NoWorkers final {
  public:
    MLE_NO_COPY_MOVE(NoWorkers)
    NoWorkers() {
        for (usize i = 0; i < Jobs::i().worker_count_; ++i) {
            jobs_.push_back(Jobs::i().run({.name = "Wait"}, [this] { go_.wait(); }));  // No FRAME job, or a waiting thread helps with it.
        }
    }
    ~NoWorkers() {
        go_.count_down();
        for (const auto& job : jobs_) {
            Jobs::i().wait(job);
        }
    }

  private:
    std::latch go_{1};
    std::vector<JobHnd> jobs_;
};
constexpr vec4u8 RED{255, 0, 0, 255};
constexpr vec4u8 GREEN{0, 255, 0, 255};
constexpr vec4u8 BLUE{0, 0, 255, 255};
/// The brighter field of the picture that is shown while another one loads
constexpr vec4u8 GREY{110, 110, 110, 255};
constexpr vec4u8 MAGENTA{255, 0, 255, 255};

/// The colors of compressed pictures are not exact.
inline ::testing::AssertionResult isLike(vec4u8 a, vec4u8 b) {
    const bool ok = glm::all(glm::lessThan(glm::abs(vec4i{a} - vec4i{b}), vec4i{4}));
    return ok ? ::testing::AssertionSuccess() : ::testing::AssertionFailure() << fmt::format("{} is not {}", Color{vec4u{a}}, Color{vec4u{b}});
}

/// Every line of the log that is not only for people who look for a mistake in Lua
inline std::string withoutDebug(const std::string& text) {
    std::string ret;
    for (const auto line : split(text, '\n', false)) {
        ret += line.starts_with("Running ") ? "" : fmt::format("{}\n", line);
    }
    return ret;
}

/// How often a text is in another one
inline usize count(std::string_view text, std::string_view part) {
    usize ret = 0;
    for (auto at = text.find(part); at != std::string_view::npos; at = text.find(part, at + 1)) {
        ++ret;
    }
    return ret;
}
