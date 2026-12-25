// Is the indirect light fast enough, and is it right?
//
// Cascades folder        Times of all passes, and pictures: without it, with it, and exact
// Cascades folder quick  Only to see that the program works, also on a slow card
//
// Other programs use the card too, so run it more than once.

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>
#include <map>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "kit/card/CardInputs.h"
#include "kit/light/CascadeSlice.h"
#include "kit/light/Metrics.h"
#include "kit/light/Parallel.h"
#include "kit/light/Scenes.h"
#include "mle/core/Core.h"
#include "mle/core/Threads.h"
#include "mle/gpu/Gpu.h"
#include "mle/gpu/Readback.h"

using namespace mle;
using namespace std::chrono_literals;

namespace {
constexpr u32 GUARD = 16;  ///< Texels around the visible picture

light::View viewOf(vec2u size, const light::Camera& camera = {}) {
    return {camera, size, GUARD * cascades::Layout::texelFor(size)};
}

/// Runs a frame in which the cascades do their work `views` times. after(g, out) can add passes.
template <typename F>
GpuPoint frame(const RadianceCascades& cascades, const light::CardInputs& inputs, GraphCache& cache, u32 views, const F& after) {
    check(Gpu::i().beginFrame());
    Graph g{Gpu::i().frame(), cache};
    const auto in = inputs.import(g);
    for (u32 i = 0; i < views; ++i) {
        const auto out = cascades.draw(g, in);
        MLE_CHECK(out.has_value(), "the picture is too small");
        after(g, *out);
    }
    g.execute();
    return unwrap(Gpu::i().endFrame());
}

struct Times {
    f32 median = 0.0F;
    f32 p95 = 0.0F;
};
Times timesOf(std::vector<f32> all) {
    std::ranges::sort(all);
    return {all.at(all.size() / 2), all.at(all.size() * 95 / 100)};
}

/// Milliseconds of each pass, those of all mips or cascades with a number of their own, and of all together.
std::map<std::string, Times> measure(const RadianceCascades& cascades, const light::CardInputs& inputs, u32 frames, bool busy) {
    constexpr u32 WARM_UP = 40;
    const u32 views = busy ? 4 : 1;  // Work without a pause, or the card saves power and is slow.
    GraphCache cache;
    std::map<std::string, std::vector<f32>> found;
    for (u32 i = 0; i < frames + WARM_UP; ++i) {
        frame(cascades, inputs, cache, views, [](Graph& g, const RadianceCascades::Out& out) {
            g.compute("Use").sample(out.light).keep().run([](Pass&) {});  // Otherwise nobody needs the light, and nothing runs.
        });
        if (!busy) {
            std::this_thread::sleep_for(15ms);
        }
        if (i < WARM_UP) {
            continue;
        }
        std::map<std::string, f32> sums;
        for (const GraphTime& time : cache.times()) {
            const std::string name{time.name.text};
            if (name.starts_with("RC.")) {
                sums[time.number == NO_INDEX ? name : fmt::format("{} {}", name, time.number)] += time.ms / as<f32>(views);
                sums["all"] += time.ms / as<f32>(views);
            }
        }
        for (const auto& [name, ms] : sums) {
            found[name].push_back(ms);
        }
    }
    std::map<std::string, Times> ret;
    for (auto& [name, all] : found) {
        ret[name] = timesOf(std::move(all));
    }
    return ret;
}

void measureAll(bool quick) {
    constexpr std::array QUALITIES = {std::pair{GiQuality::LOW, "Low"}, std::pair{GiQuality::MEDIUM, "Medium"}, std::pair{GiQuality::HIGH, "High"}};
    const std::vector<vec2u> sizes = quick ? std::vector<vec2u>{{160, 90}} : std::vector<vec2u>{{1920, 1080}, {2560, 1440}, {3840, 2160}};
    const u32 frames = quick ? 4 : 300;
    const auto scene = unwrap(light::makeScene("yard"));
    fmt::print("Milliseconds on the card, median (95% are faster than). Scene: yard\n");
    for (const vec2u size : sizes) {
        const auto in = light::renderInputs(scene, viewOf(size));
        const light::CardInputs inputs{in, scene};
        check(Gpu::i().wait(unwrap(Gpu::i().waitUploads())));
        for (const auto& [quality, name] : QUALITIES) {
            const RadianceCascades cascades{quality};
            const auto times = measure(cascades, inputs, frames, true);
            fmt::print("{}x{} {:<6} {:.3f} ({:.3f})", size.x, size.y, name, times.at("all").median, times.at("all").p95);
            if (quality == GiQuality::MEDIUM) {
                const Times idle = measure(cascades, inputs, quick ? 1 : 60, false).at("all");
                fmt::print("   with pauses between pictures: {:.3f} ({:.3f})", idle.median, idle.p95);
            }
            fmt::print("\n");
            for (const auto& [pass, time] : times) {
                if (pass != "all") {
                    fmt::print("    {:<14} {:.4f} ({:.4f})\n", pass, time.median, time.p95);
                }
            }
        }
    }
}

/// Three pictures next to each other: only direct light, with the light of the card, and with exact light.
void picture(const std::filesystem::path& folder, std::string_view name, const light::Camera& camera, std::string_view suffix, bool quick) {
    const vec2u size = quick ? vec2u{80, 64} : vec2u{640, 360};
    const auto scene = unwrap(light::makeScene(name));
    const light::View view = viewOf(size, camera);
    const auto in = light::renderInputs(scene, view);
    const light::CardInputs inputs{in, scene};
    check(Gpu::i().wait(unwrap(Gpu::i().waitUploads())));
    const RadianceCascades cascades;
    const vec2u extent = view.extent();
    const auto read_back = unwrap(Gpu::i().create(BufferCI{.name = "Light", .size = imageBytes(Fmt::RGBA16F, extent), .readback = true}));
    GraphCache cache;
    const auto point = frame(cascades, inputs, cache, 1, [&](Graph& g, const RadianceCascades::Out& out) { g.copy(out.light, g.import(*read_back)); });
    check(Gpu::i().wait(point));

    const usize count = as<usize>(size.x) * size.y;
    std::vector<vec3f> card(count);
    std::vector<vec3f> exact(count);
    light::parallelFor(count, 256, [&](usize begin, usize end) {
        for (usize i = begin; i < end; ++i) {
            const vec2u pixel = vec2u{i % size.x, i / size.x} + view.guard();
            u64 half = 0;
            std::memcpy(&half, read_back->data() + (((as<usize>(pixel.y) * extent.x) + pixel.x) * sizeof(u64)), sizeof(u64));
            card[i] = vec3f{glm::unpackHalf4x16(half)} * glm::pi<f32>();
            exact[i] = light::worldIrradiance(scene, {.pos = in.position(pixel), .normal = in.normal[pixel]}, {.sky = 256, .light = 16}).light[0];
        }
    });
    const auto errors = light::compare(card, exact);
    fmt::print("{}{}: mean error {:.1f}%, 99% of all places are better than {:.0f}%, {:+.1f}% too bright\n", name, suffix, errors.mean * 100.0F,
               errors.p99 * 100.0F, errors.bias * 100.0F);

    const auto color = [&](usize i, vec3f light) {
        const vec2u pixel = vec2u{i % size.x, i / size.x} + view.guard();
        return (in.albedo[pixel] * light / glm::pi<f32>()) + in.source[pixel] + in.media[pixel].emission;
    };
    f32 sum = 0.0F;
    for (usize i = 0; i < count; ++i) {
        sum += std::min(4.0F, light::brightness(color(i, exact[i])) / 3.0F);
    }
    const f32 exposure = 0.45F * as<f32>(count) / std::max(1e-6F, sum);
    Bytes bytes(count * 3 * 4);
    for (usize i = 0; i < count; ++i) {
        const std::array colors = {color(i, vec3f{0.0F}), color(i, card[i]), color(i, exact[i])};
        for (usize k = 0; k < colors.size(); ++k) {
            const vec3f seen = glm::pow(1.0F - glm::exp(-exposure * colors.at(k)), vec3f{1.0F / 2.2F});
            const usize at = (((i / size.x) * size.x * 3) + (k * size.x) + (i % size.x)) * 4;
            const u32 packed = glm::packUnorm4x8(vec4f{seen, 1.0F});
            std::memcpy(&bytes[at], &packed, sizeof(packed));
        }
    }
    check(savePng(folder / fmt::format("{}{}.png", name, suffix), Fmt::RGBA8, {size.x * 3, size.y}, std::move(bytes)));
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        fmt::print("Cascades folder [quick]\n");
        return 1;
    }
    const std::filesystem::path folder = std::filesystem::absolute(argv[1]);
    const bool quick = argc > 2 && std::string_view{argv[2]} == "quick";
    std::filesystem::create_directories(folder);
    const Core core{{.name = "Cascades"}};
    threads::setCurrent(ThreadRole::RENDER, "main");
    const ServiceScope<Gpu> gpu{Gpu::CI{.app = "Cascades", .headless = true, .validation = quick ? Validation::AUTO : Validation::OFF}};
    if (isError(gpu.result())) {
        fmt::print("{}\n", Gpu::error());
        return 1;
    }
    const ServiceScope<Pipelines> pipelines;
    fmt::print("{}\n", Gpu::i().card().props.deviceName.data());
    for (const std::string_view name : {"yard", "room", "enemies", "projectiles", "lava_river", "sunlit_wall", "crown_lamp", "seed7"}) {
        picture(folder, name, {}, "", quick);
    }
    picture(folder, "yard", {.pitch = 0.8F}, "_flat", quick);
    picture(folder, "enemies", {.pitch = 0.8F}, "_flat", quick);
    measureAll(quick);
    threads::setCurrent(ThreadRole::MAIN, "main");
    return 0;
}
