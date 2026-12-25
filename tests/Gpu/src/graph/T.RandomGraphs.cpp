#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <span>
#include <vector>

#include "../GpuTest.h"
#include "mle/gpu/Readback.h"
#include "mle/graph/Graph.h"
#include "mle/utils/RNG.h"
#include "shaders/mix.h"

// Random graphs with every kind of pass. Every pass does the same to a model on the CPU.

namespace {
constexpr u32 SIZE = 8;                   // Of the first mip
constexpr u32 BUFFER_SIZE = SIZE * SIZE;  // Pixels
constexpr usize MAX_MIX = 3;

/// The bits of a value from 0 to 255 divided by 256, like in mix.glsl. Every format can store them, depth too.
using Pixel = u32;
Pixel pixelOf(u32 value) {
    return std::bit_cast<Pixel>(as<f32>(value % 256) / 256.0F);
}
u32 valueOf(Pixel pixel) {
    return as<u32>(std::bit_cast<f32>(pixel) * 256.0F);
}
Pixel randomPixel(RNG& rng) {
    return pixelOf(as<u32>(rng.rngu(0, 255)));
}
bool isDepth(Fmt format) {
    return format == Fmt::D32F;
}
vec4f clearFor(Fmt format, Pixel pixel) {
    if (format == Fmt::RGBA8) {
        return vec4f{pixel & 255U, (pixel >> 8U) & 255U, (pixel >> 16U) & 255U, pixel >> 24U} / 255.0F;
    }
    return vec4f{format == Fmt::R32_UINT ? as<f32>(pixel) : std::bit_cast<f32>(pixel)};
}
vk::ClearColorValue colorFor(Fmt format, Pixel pixel) {
    const auto value = clearFor(format, pixel);
    return format == Fmt::R32_UINT ? vk::ClearColorValue{.uint32 = std::array{pixel, 0U, 0U, 0U}}
                                   : vk::ClearColorValue{.float32 = std::array{value.x, value.y, value.z, value.w}};
}

struct Rect {
    vec2u offset{};
    vec2u extent{};
};
Rect randomRect(RNG& rng, vec2u size) {
    Rect ret;
    ret.offset = {rng.rngu(0, size.x - 1), rng.rngu(0, size.y - 1)};
    ret.extent = {rng.rngu(1, size.x - ret.offset.x), rng.rngu(1, size.y - ret.offset.y)};
    return ret;
}
/// Calls f(x, y) for each pixel.
template <typename F>
void forPixels(const Rect& rect, const F& f) {
    for (u32 y = rect.offset.y; y < rect.offset.y + rect.extent.y; ++y) {
        for (u32 x = rect.offset.x; x < rect.offset.x + rect.extent.x; ++x) {
            f(x, y);
        }
    }
}

/// One mip of one layer, or a buffer
struct Part {
    vec2u size{SIZE, SIZE};
    std::vector<Pixel> pixels{};
    bool written = false;

    [[nodiscard]] Pixel& at(u32 x, u32 y) { return pixels[(usize{y} * size.x) + x]; }
    [[nodiscard]] Pixel at(u32 x, u32 y) const { return pixels[(usize{y} * size.x) + x]; }
};
/// An image or a buffer of the graph and what has to be in it
struct Thing {
    bool is_image = false;
    bool only_read = false;
    GraphImage image{};
    GraphBuffer buffer{};
    std::vector<Part> parts{};

    [[nodiscard]] Part& part(const ImageRange& range) { return is_image ? parts[(usize{range.mip} * image.range().layers) + range.layer] : parts.front(); }
    [[nodiscard]] bool hasMip(u32 mip) const { return !is_image || mip < image.range().mips; }
};

/// What a mixing pass reads
struct Source {
    MixFrom from{};  // As far as it is known before the pass runs
    GraphImage image{};
    GraphBuffer buffer{};
    Part part{};
};
/// And what it writes
struct Target {
    MixTo to{};
    GraphImage image{};
    GraphBuffer buffer{};
    Part* part = nullptr;
};
u32 kindOf(const Thing& thing) {
    if (!thing.is_image) {
        return MIX_BUFFER;
    }
    return thing.image.format() == Fmt::RGBA8 ? MIX_RGBA8 : (thing.image.format() == Fmt::R32_UINT ? MIX_UINT : MIX_FLOAT);
}
Source sourceOf(Thing& thing, const GraphImage& image) {
    const auto& part = thing.part(image.range());
    const MixFrom from{.pixels = 0, .image = 0, .kind = kindOf(thing), .array = 0, .layer = 0, .mip = 0, .pad = 0, .size = part.size};
    return {.from = from, .image = image, .buffer = thing.buffer, .part = part};
}
/// The value that mix.glsl calculates for a pixel
u32 newValue(const std::vector<Source>& sources, u32 add, u32 x, u32 y) {
    u32 ret = add + x + (3 * y);
    for (u32 i = 0; i < sources.size(); ++i) {
        const auto& part = sources[i].part;
        ret += (i + 1) * valueOf(part.at(x % part.size.x, y % part.size.y));
    }
    return ret;
}
/// Gives the shaders all numbers and addresses.
GpuPtr<Mix> fillIn(const Pass& p, const std::vector<Source>& sources, const std::vector<Target>& targets, u32 add) {
    const auto mix = Gpu::i().frame().alloc<Mix>();
    Mix all{.from = {}, .to = {}, .froms = as<u32>(sources.size()), .tos = as<u32>(targets.size()), .add = add, .pad = 0};
    for (usize i = 0; i < sources.size(); ++i) {
        all.from[i] = sources[i].from;
        all.from[i].kind == MIX_BUFFER ? void(all.from[i].pixels = p.addr(sources[i].buffer)) : void(all.from[i].image = p.tex(sources[i].image));
    }
    for (usize i = 0; i < targets.size(); ++i) {
        all.to[i] = targets[i].to;
        if (targets[i].to.kind == MIX_BUFFER) {
            all.to[i].pixels = p.addr(targets[i].buffer);
        } else if (targets[i].image.range().mips == 1) {  // Targets of a draw are none that shaders write.
            all.to[i].image = p.img(targets[i].image);
        }
    }
    *mix.cpu = all;
    return mix.gpu;
}

class RandomPasses {
  public:
    RandomPasses(Graph& g, RNG& rng, std::vector<Thing>& things) :
        g_(g),
        rng_(rng),
        things_(things) {}

    void add(u32 number);
    /// Copies something to `log`, so that somebody sees what is in it now. False when there is nothing.
    bool look(const GraphBuffer& log, u32 place, std::vector<Pixel>& expected);

  private:
    // Without shaders
    void fill(u32 number);
    void copy(u32 number);
    void drawRects(u32 number);
    // With them
    void compute(u32 number);
    void draw(u32 number);

    template <typename Builder>
    std::vector<Source> addSources(Builder& pass);
    /// Images with this mip and buffers
    std::vector<Target> pickTargets(u32 mip);
    /// A buffer with numbers for indirect work, from a pass of its own
    GraphBuffer numbers(const std::vector<u32>& values);

    GraphImage randomPart(const Thing& thing, u32 mip) { return thing.image.mip(mip).layer(as<u32>(rng_.rngu(0, thing.image.range().layers - 1))); }
    Thing& randomThing() { return rng_.pick(std::span{things_}); }
    [[nodiscard]] bool isFree(const Part& part) const { return !std::ranges::contains(used_, &part); }

    Graph& g_;
    RNG& rng_;
    std::vector<Thing>& things_;
    std::vector<const Part*> used_;  // What the pass that is declared now writes
    bool other_name_ = false;
};

void RandomPasses::add(u32 number) {
    used_.clear();
    const f32 kind = rng_.rngf();
    if (kind < 0.1F) {
        fill(number);
    } else if (kind < 0.25F) {
        copy(number);
    } else if (kind < 0.4F) {
        drawRects(number);
    } else if (kind < 0.7F) {
        compute(number);
    } else {
        draw(number);
    }
}

bool RandomPasses::look(const GraphBuffer& log, u32 place, std::vector<Pixel>& expected) {
    auto& thing = randomThing();
    const auto image = thing.is_image ? randomPart(thing, as<u32>(rng_.rngu(0, thing.image.range().mips - 1))) : GraphImage{};
    const auto& part = thing.part(image.range());
    if (!part.written) {
        return false;
    }
    std::ranges::copy(part.pixels, expected.begin() + as<isize>(usize{place} * BUFFER_SIZE));
    const u64 offset = u64{place} * BUFFER_SIZE * sizeof(Pixel);
    auto pass = g_.copy("Look", place);
    if (thing.is_image) {
        pass.from(image).to(log).run(
            [=](Pass& p) { p.copy(p.image(image), {.mip = image.range().mip, .layer = image.range().layer}, p.buffer(log).vk(), offset); });
    } else {
        pass.from(thing.buffer).to(log).run([=, from = thing.buffer](Pass& p) { p.copy(p.buffer(from).vk(), 0, p.buffer(log).vk(), offset, from.size()); });
    }
    return true;
}

void RandomPasses::fill(u32 number) {
    auto& thing = randomThing();
    if (thing.only_read) {
        return;
    }
    const auto pixel = randomPixel(rng_);
    const auto image = thing.is_image ? randomPart(thing, as<u32>(rng_.rngu(0, thing.image.range().mips - 1))) : GraphImage{};
    auto& part = thing.part(image.range());
    std::ranges::fill(part.pixels, pixel);
    part.written = true;
    auto pass = g_.copy("Fill", number);
    if (!thing.is_image) {
        pass.to(thing.buffer).run([=, buffer = thing.buffer](Pass& p) { p.vk().fillBuffer(p.buffer(buffer).vk(), 0, vk::WholeSize, pixel); });
        return;
    }
    pass.to(image).run([=](Pass& p) {
        constexpr auto LAYOUT = vk::ImageLayout::eTransferDstOptimal;
        const vk::ImageSubresourceRange range{fmtInfo(image.format()).aspect, image.range().mip, 1, image.range().layer, 1};
        if (isDepth(image.format())) {
            p.vk().clearDepthStencilImage(p.image(image).vk(), LAYOUT, vk::ClearDepthStencilValue{.depth = std::bit_cast<f32>(pixel)}, range);
        } else {
            p.vk().clearColorImage(p.image(image).vk(), LAYOUT, colorFor(image.format(), pixel), range);
        }
    });
}

void RandomPasses::copy(u32 number) {
    auto& from = randomThing();
    auto& to = randomThing();
    const u32 mip = as<u32>(rng_.rngu(0, 2));
    if (!from.hasMip(mip) || !to.hasMip(mip) || to.only_read) {
        return;
    }
    const auto from_image = from.is_image ? randomPart(from, mip) : GraphImage{};
    const auto to_image = to.is_image ? randomPart(to, mip) : GraphImage{};
    auto& source = from.part(from_image.range());
    auto& target = to.part(to_image.range());
    // Colors cannot be copied to a depth. And a buffer that has nothing yet would not get all of its pixels.
    const bool fits = !from.is_image || !to.is_image || isDepth(from_image.format()) == isDepth(to_image.format());
    if (!source.written || &source == &target || !fits || (!to.is_image && !target.written)) {
        return;
    }
    const auto size = to.is_image ? target.size : source.size;
    const auto rect = target.written && rng_.maybe() ? randomRect(rng_, size) : Rect{.extent = size};
    // In a buffer the pixels of the rectangle come one after the other.
    u32 i = 0;
    forPixels(rect, [&](u32 x, u32 y) {
        const Pixel pixel = from.is_image ? source.at(x, y) : source.pixels[i];
        (to.is_image ? target.at(x, y) : target.pixels[i]) = pixel;
        ++i;
    });
    target.written = true;

    const auto part = [rect](const GraphImage& image) {
        return ImagePart{.mip = image.range().mip, .layer = image.range().layer, .offset = rect.offset, .extent = rect.extent};
    };
    auto pass = g_.copy("Copy", number);
    if (from.is_image && to.is_image) {
        pass.from(from_image).to(to_image).run([=](Pass& p) { p.copy(p.image(from_image), part(from_image), p.image(to_image), part(to_image)); });
    } else if (from.is_image) {
        pass.from(from_image).to(to.buffer).run([=, b = to.buffer](Pass& p) { p.copy(p.image(from_image), part(from_image), p.buffer(b).vk(), 0); });
    } else if (to.is_image) {
        pass.from(from.buffer).to(to_image).run([=, a = from.buffer](Pass& p) { p.copy(p.buffer(a).vk(), 0, p.image(to_image), part(to_image)); });
    } else {
        pass.from(from.buffer).to(to.buffer).run([=, a = from.buffer, b = to.buffer](Pass& p) {
            p.copy(p.buffer(a).vk(), 0, p.buffer(b).vk(), 0, u64{rect.extent.x} * rect.extent.y * sizeof(Pixel));
        });
    }
}

void RandomPasses::drawRects(u32 number) {
    std::vector<vk::ClearAttachment> clears;
    std::vector<vk::ClearRect> rects;
    const u32 mip = as<u32>(rng_.rngu(0, 2));
    u32 colors = 0;
    bool has_depth = false;
    auto pass = g_.graphics("Rects", number);
    for (u64 tries = rng_.rngu(1, 4); tries > 0; --tries) {
        auto& thing = randomThing();
        if (!thing.is_image || !thing.hasMip(mip) || thing.only_read) {
            continue;
        }
        const auto image = randomPart(thing, mip);
        auto& part = thing.part(image.range());
        const bool is_depth = isDepth(image.format());
        if (!isFree(part) || (is_depth && has_depth)) {
            continue;
        }
        used_.push_back(&part);
        has_depth |= is_depth;
        const auto pixel = randomPixel(rng_);
        const u64 kind = rng_.rngu(part.written ? 0 : 1, 2);
        const auto load = std::array{GraphLoad{Keep{}}, GraphLoad{Clear{clearFor(image.format(), pixel)}}, GraphLoad{Discard{}}}.at(kind);
        is_depth ? pass.depth(image, load) : pass.color(image, load);
        if (kind == 1) {
            std::ranges::fill(part.pixels, pixel);
        }
        for (u64 count = kind == 2 ? 1 : rng_.rngu(0, 2); count > 0; --count) {
            const auto rect = kind == 2 ? Rect{.extent = part.size} : randomRect(rng_, part.size);
            const auto color = randomPixel(rng_);
            forPixels(rect, [&](u32 x, u32 y) { part.at(x, y) = color; });
            vk::ClearAttachment clear{.aspectMask = fmtInfo(image.format()).aspect, .colorAttachment = is_depth ? 0 : colors};
            if (is_depth) {
                clear.clearValue.depthStencil.depth = std::bit_cast<f32>(color);
            } else {
                clear.clearValue.color = colorFor(image.format(), color);
            }
            clears.push_back(clear);
            rects.push_back({
                .rect = {.offset = {as<i32>(rect.offset.x), as<i32>(rect.offset.y)}, .extent = {rect.extent.x, rect.extent.y}},
                .layerCount = 1,
            });
        }
        part.written = true;
        colors += is_depth ? 0 : 1;
    }
    pass.run([clears, rects](Pass& p) {
        for (usize i = 0; i < clears.size(); ++i) {
            p.vk().clearAttachments(clears[i], rects[i]);
        }
    });
}

template <typename Builder>
std::vector<Source> RandomPasses::addSources(Builder& pass) {
    std::vector<Source> ret;
    for (u64 tries = rng_.rngu(0, MAX_MIX); tries > 0; --tries) {
        auto& thing = randomThing();
        const auto part_image = thing.is_image ? randomPart(thing, as<u32>(rng_.rngu(0, thing.image.range().mips - 1))) : GraphImage{};
        const auto& range = part_image.range();
        const auto& part = thing.part(range);
        if (!part.written || !isFree(part)) {
            continue;
        }
        auto source = sourceOf(thing, part_image);
        const bool can_read_all = std::ranges::all_of(thing.parts, [&](const Part& p) { return p.written && isFree(p); });
        if (thing.is_image && can_read_all && source.from.kind != MIX_UINT && rng_.maybe()) {
            // One number for all of the image
            source.image = thing.image;
            source.from.array = thing.image.range().layers > 1 ? 1 : 0;
            source.from.layer = range.layer;
            source.from.mip = range.mip;
        }
        thing.is_image ? pass.sample(source.image) : pass.read(thing.buffer);
        ret.push_back(std::move(source));
    }
    return ret;
}

GraphBuffer RandomPasses::numbers(const std::vector<u32>& values) {
    const auto pipeline = Pipelines::i().add<NumbersPC>(ComputeCI{.name = "Numbers", .shader = "shaders/numbers.comp"});
    const auto to = g_.buffer("Numbers", values.size() * sizeof(u32));
    g_.compute("Numbers").write(to).run([=](Pass& p) {
        const auto from = Gpu::i().frame().alloc<u32>(values.size());
        std::ranges::copy(values, from.cpu);
        p.dispatch(pipeline, {.from = from.gpu, .to = p.addr(to), .count = as<u32>(values.size()), .pad = 0}, Pass::Groups{{values.size(), 1}});
    });
    return to;
}

std::vector<Target> RandomPasses::pickTargets(u32 mip) {
    std::vector<Target> ret;
    const vec2u size = mipExtent({SIZE, SIZE}, mip);
    for (u64 tries = rng_.rngu(1, MAX_MIX); tries > 0; --tries) {
        auto& thing = randomThing();
        if (thing.only_read || !thing.hasMip(mip) || (thing.is_image && isDepth(thing.image.format()))) {
            continue;
        }
        const auto image = thing.is_image ? randomPart(thing, mip) : GraphImage{};
        auto& part = thing.part(image.range());
        if (!isFree(part) || (!part.written && part.size != size)) {
            continue;
        }
        used_.push_back(&part);
        const auto rect = part.written ? randomRect(rng_, size) : Rect{.extent = size};
        const u32 adds = part.written && rng_.maybe() ? 1 : 0;
        const MixTo to{.pixels = 0, .image = 0, .kind = kindOf(thing), .adds = adds, .pad = 0, .offset = rect.offset, .extent = rect.extent};
        ret.push_back({.to = to, .image = image, .buffer = thing.buffer, .part = &part});
    }
    return ret;
}

void RandomPasses::compute(u32 number) {
    const u32 mip = as<u32>(rng_.rngu(0, 2));
    const vec2u size = mipExtent({SIZE, SIZE}, mip);
    const auto targets = pickTargets(mip);
    const u32 add = as<u32>(rng_.rngu(0, 255));
    const auto pipeline = Pipelines::i().add<MixPC>(ComputeCI{.name = "Mix", .shader = "shaders/mix.comp"});
    const u32 halves = rng_.maybe(0.3F) ? 2 : 1;  // Two passes at once, each for one half of the pixels
    const auto groups = rng_.maybe(0.3F) ? std::optional{numbers({SIZE / 2, SIZE / 4, 1})} : std::nullopt;
    const RNG same = rng_;
    other_name_ = !other_name_;  // Or it would overlap with the one before too.
    std::vector<Source> sources;
    for (u32 half = 0; half < halves; ++half) {
        rng_ = same;  // Both read the same.
        auto pass = g_.compute(other_name_ ? Literal{"Other mix"} : Literal{"Mix"}, number);
        sources = addSources(pass);
        auto to = targets;
        for (auto& target : to) {
            const auto add_to = [&](const auto& handle) { target.to.adds != 0 ? pass.readWrite(handle) : pass.write(handle); };
            target.to.kind == MIX_BUFFER ? add_to(target.buffer) : add_to(target.image);
            const u32 left = target.to.extent.x / halves;
            target.to.offset.x += half * left;
            target.to.extent.x = half + 1 < halves ? left : target.to.extent.x - (half * left);
        }
        if (halves > 1) {
            pass.overlap();
        }
        if (groups) {
            pass.indirect(*groups);
        }
        pass.run([=, by_image = !targets.empty() && targets.front().to.kind != MIX_BUFFER](Pass& p) {
            const MixPC constants{.mix = fillIn(p, sources, to, add), .size = {}, .depth = 0, .pad = 0};
            if (groups) {
                p.bind(pipeline, constants);
                p.dispatchIndirect(*groups);
            } else {
                p.dispatch(pipeline, constants, by_image ? p.groups(to.front().image) : Pass::Groups{size});
            }
        });
    }

    for (u32 i = 0; i < targets.size(); ++i) {
        const auto& to = targets[i].to;
        auto& part = *targets[i].part;
        forPixels({to.offset, to.extent}, [&](u32 x, u32 y) {
            const u32 old = to.adds != 0 ? valueOf(part.at(x, y)) : 0;
            part.at(x, y) = pixelOf(newValue(sources, add, x, y) + i + old);
        });
        part.written = true;
    }
}

void RandomPasses::draw(u32 number) {
    auto& thing = randomThing();
    const u32 mip = as<u32>(rng_.rngu(0, 2));
    if (!thing.is_image || thing.only_read || !thing.hasMip(mip)) {
        return;
    }
    const auto image = randomPart(thing, mip);
    auto& part = thing.part(image.range());
    used_.push_back(&part);
    const bool is_depth = isDepth(image.format());

    // Numbers for one of the two indirect draws, and for the second one the indices behind them
    const std::vector<std::vector<u32>> all_numbers = {{}, {}, {4, 1, 0, 0}, {4, 1, 0, 0, 0, 3, 2, 1, 0}};
    const auto& numbers_for = all_numbers[rng_.rngu(0, 3)];
    const bool has_indices = numbers_for.size() > 4;
    const auto indirect = numbers_for.empty() ? GraphBuffer{} : numbers(numbers_for);
    auto pass = g_.graphics("Mix", number);
    auto sources = addSources(pass);
    const Part* depth = nullptr;  // That it is tested against
    for (auto& other : things_) {
        if (is_depth || depth != nullptr || !other.is_image || !other.hasMip(mip) || !isDepth(other.image.format())) {
            continue;
        }
        const auto depth_image = randomPart(other, mip);
        if (const auto& there = other.part(depth_image.range()); there.written) {
            pass.depthRead(depth_image);
            depth = &there;
            if (sources.size() < MAX_MIX) {
                sources.push_back(sourceOf(other, depth_image));  // Shaders may read it too, without sample().
            }
        }
    }
    const bool tested = is_depth ? rng_.maybe() : depth != nullptr;
    const auto before = randomPixel(rng_);
    const u64 kind = rng_.rngu(part.written ? 0 : 1, tested ? 1 : 2);
    const auto load = std::array{GraphLoad{Keep{}}, GraphLoad{Clear{clearFor(image.format(), before)}}, GraphLoad{Discard{}}}.at(kind);
    is_depth ? pass.depth(image, load) : pass.color(image, load);
    if (indirect.size() > 0) {
        pass.indirect(indirect);
    }
    if (has_indices) {
        pass.index(indirect);
    }

    const auto rect = kind == 2 ? Rect{.extent = part.size} : randomRect(rng_, part.size);
    const u32 add = as<u32>(rng_.rngu(0, 255));
    const f32 z = (as<f32>(rng_.rngu(0, 255)) + 0.5F) / 256.0F;  // Of the quad, and never the same as what is there
    if (kind == 1) {
        std::ranges::fill(part.pixels, before);
    }
    forPixels(rect, [&](u32 x, u32 y) {
        const Pixel pixel = pixelOf(newValue(sources, add, x, y));
        const f32 new_depth = is_depth ? std::bit_cast<f32>(pixel) : z;
        if (!tested || new_depth >= std::bit_cast<f32>((is_depth ? part : *depth).at(x, y))) {
            part.at(x, y) = pixel;
        }
    });
    part.written = true;

    GraphicsCI ci{.name = "Mix", .vert = "shaders/mix.vert", .depth_test = tested, .depth_write = is_depth, .topology = Topology::TRIANGLE_STRIP};
    ci.frag = is_depth ? "shaders/mix_depth.frag" : (image.format() == Fmt::R32_UINT ? "shaders/mix_uint.frag" : "shaders/mix.frag");
    ci.colors = is_depth ? std::vector<Fmt>{} : std::vector{image.format()};
    ci.depth = is_depth || depth != nullptr ? Fmt::D32F : Fmt::UNDEFINED;
    const auto pipeline = Pipelines::i().add<MixPC>(ci);
    const Target target{.to = {.pixels = 0, .image = 0, .kind = kindOf(thing), .adds = 0, .pad = 0, .offset = rect.offset, .extent = rect.extent}};
    pass.run([=, size = vec2f{part.size}](Pass& p) {
        p.bind(pipeline, {.mix = fillIn(p, sources, {target}, add), .size = size, .depth = z, .pad = 0});
        if (has_indices) {
            p.indices(indirect, sizeof(vk::DrawIndexedIndirectCommand));
            p.drawIndexedIndirect(indirect, 0, 1);
        } else if (indirect.size() > 0) {
            p.drawIndirect(indirect, 0, 1);
        } else {
            p.draw(4);
        }
    });
}

Thing makeImage(const GraphImage& image) {
    Thing ret{.is_image = true, .image = image};
    for (u32 mip = 0; mip < image.range().mips; ++mip) {
        const auto extent = image.mip(mip).extent();
        for (u32 layer = 0; layer < image.range().layers; ++layer) {
            ret.parts.push_back({.size = extent, .pixels = std::vector<Pixel>(usize{extent.x} * extent.y)});
        }
    }
    return ret;
}
Thing makeBuffer(const GraphBuffer& buffer) {
    Thing ret{.buffer = buffer};
    ret.parts.push_back({.pixels = std::vector<Pixel>(BUFFER_SIZE)});
    return ret;
}
}  // namespace

TEST(RandomGraphs, HaveThePixelsOfTheModel) {
    constexpr u32 GRAPHS = 200;
    constexpr u32 LOOKS = 10;
    constexpr std::array FORMATS = {Fmt::RGBA8, Fmt::R32_UINT, Fmt::R32F, Fmt::D32F};
    constexpr auto USE = ImageUseFlags{ImageUseFlagBits::TARGET} | ImageUseFlagBits::STORAGE;
    auto& gpu = Gpu::i();
    GraphCache cache;
    usize passes = 0;
    usize runs = 0;

    // What stays goes through all graphs, and so does its model.
    const auto staying_image =
        unwrap(gpu.create(ImageCI{.name = "Stays", .format = Fmt::R32_UINT, .extent = {SIZE, SIZE}, .mips = 3, .layers = 2, .use = USE}));
    const auto staying_buffer = unwrap(gpu.create(BufferCI{.name = "Stays", .size = BUFFER_SIZE * sizeof(Pixel)}));
    std::vector<Part> image_parts;
    std::vector<Part> buffer_parts;
    std::vector<Part> old_parts;

    // Nobody waits for the last graphs, so the next one runs at the same time when a barrier between frames is missing.
    struct Running {
        u64 seed = 0;
        GpuPoint point;
        BufferHnd log;
        std::vector<Pixel> expected;
    };
    std::vector<Running> running;
    const auto look = [&](usize left) {
        while (running.size() > left) {
            const auto& [seed, point, log, expected] = running.front();
            check(gpu.wait(point, FOREVER));
            ASSERT_TRUE(same({log->data(), log->size()}, toBytes(expected))) << "seed " << seed;
            running.erase(running.begin());
        }
    };

    for (u64 seed = 1; seed <= GRAPHS; ++seed) {
        RNG rng{seed};
        auto log = unwrap(gpu.create(BufferCI{.name = "Log", .size = u64{LOOKS} * BUFFER_SIZE * sizeof(Pixel), .readback = true}));
        std::vector<Pixel> expected(usize{LOOKS} * BUFFER_SIZE);
        const auto point = runFrame([&](GpuFrame& frame) {
            Graph g{frame, cache};
            std::vector<Thing> things;
            things.push_back(makeImage(g.import(*staying_image)));
            things.push_back(makeBuffer(g.import(*staying_buffer)));
            if (seed > 1) {
                things[0].parts = image_parts;
                things[1].parts = buffer_parts;
            }
            const auto nothing = randomPixel(rng);
            const auto [prev, cur, prev_valid] =
                g.history("History", {.format = Fmt::R32F, .extent = {SIZE, SIZE}, .mips = 2, .clear = clearFor(Fmt::R32F, nothing)});
            things.push_back(makeImage(cur));
            things.push_back(makeImage(prev));
            things.back().only_read = true;
            const bool was_drawn = !old_parts.empty() && std::ranges::all_of(old_parts, &Part::written);
            EXPECT_EQ(prev_valid, was_drawn) << "seed " << seed;
            for (usize i = 0; i < things.back().parts.size(); ++i) {
                auto& part = things.back().parts[i];
                part.written = true;
                part.pixels = was_drawn ? old_parts[i].pixels : std::vector(part.pixels.size(), nothing);
            }
            for (u64 count = rng.rngu(1, 6); count > 0; --count) {
                const GraphImageCI ci{
                    .format = FORMATS.at(rng.rngu(0, 3)),
                    .extent = {SIZE, SIZE},
                    .mips = as<u32>(rng.rngu(1, 3)),
                    .layers = as<u32>(rng.rngu(1, 3)),
                };
                things.push_back(rng.maybe(0.8F) ? makeImage(g.image("Image", ci)) : makeBuffer(g.buffer("Buffer", BUFFER_SIZE * sizeof(Pixel))));
            }
            const auto log_buffer = g.import(*log);
            g.copy("Empty").to(log_buffer).run([=](Pass& p) { p.vk().fillBuffer(p.buffer(log_buffer).vk(), 0, vk::WholeSize, 0); });
            RandomPasses random{g, rng, things};
            u32 looks = 0;
            for (u32 i = 0, count = as<u32>(rng.rngu(1, 30)); i < count; ++i) {
                random.add(i);
                if (looks < LOOKS && rng.maybe(0.4F)) {
                    looks += random.look(log_buffer, looks, expected) ? 1 : 0;
                }
            }
            g.execute();
            passes += cache.desc_.passes.size();
            runs += cache.plan_.steps.size();
            image_parts = things[0].parts;
            buffer_parts = things[1].parts;
            old_parts = things[2].parts;
        });
        running.push_back({.seed = seed, .point = point, .log = std::move(log), .expected = std::move(expected)});
        ASSERT_NO_FATAL_FAILURE(look(FRAMES_IN_FLIGHT));
    }
    ASSERT_NO_FATAL_FAILURE(look(0));

    // What nobody has written in any of the graphs is random.
    for (u32 mip = 0; mip < 3; ++mip) {
        for (u32 layer = 0; layer < 2; ++layer) {
            const auto& part = image_parts[(mip * 2) + layer];
            ASSERT_TRUE(part.written);
            EXPECT_TRUE(same(unwrap(readback(*staying_image, mip, layer)), toBytes(part.pixels))) << mip << " " << layer;
        }
    }
    ASSERT_TRUE(buffer_parts.front().written);
    expectBytes(*staying_buffer, toBytes(buffer_parts.front().pixels));
    fmt::print("{} random graphs with {} passes, {} of them ran\n", GRAPHS, passes, runs);
}
