#include "Finish.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "mle/core/CVar.h"
#include "mle/gpu/Gpu.h"

namespace mle {
namespace {
CVar<f32> scale_setting_{"gfx.scale",
                         1.0F,
                         "Size of the inner picture. Less than 1 is faster, and the result is enlarged and sharpened",
                         {.saved = true, .min = 0.5F, .max = 1.0F, .step = 0.05F}};
CVar<bool> antialiasing_setting_{"gfx.antialiasing", true, "Makes edges smooth", {.saved = true}};
CVar<bool> steady_setting_{
    "gfx.steady_edges", true, "Thin edges don't flicker when the camera moves. gfx.taa does this too, and takes its place", {.saved = true}};
CVar<bool> taa_setting_{"gfx.taa", true, "Mixes each picture with those before it, so edges are smooth and small things don't flicker", {.saved = true}};

constexpr f32 MOST_LIGHT = 64'000.0F;  // That fits into the images

/// From 0 to 1, and 0 when it is no number
f32 share(f32 value) {
    return std::min(std::max(0.0F, value), 1.0F);
}
}  // namespace

vec2u Finish::innerSize(vec2u window) {
    return glm::max(vec2u{glm::round(vec2f{window} * scale_setting_.get())}, 1U);
}

GraphImage Finish::steady(Graph& g, const Steady& in) const {
    if (!steady_setting_.get()) {
        return in.lit;
    }
    constexpr f32 REMEMBERED = 0.12F;  // Seconds after which most of the last pictures is gone
    const auto light = g.history("Steady", {.format = Fmt::RGBA16F, .extent = in.lit.extent()});
    const auto ret = g.image("SteadyLit", {.format = DirectLight::LIT, .extent = in.lit.extent()});
    auto pass = g.compute("Steady");
    in.gbuffer.sample(pass);
    pass.sample(in.lit).sample(light.prev).write(light.cur).write(ret);
    pass.run([=, this, view = in.view, gbuffer = in.gbuffer, lit = in.lit, part = GraphHistory::newPart(in.dt, REMEMBERED)](Pass& p) {
        ViewData seen = view;
        seen.gbuffer = gbuffer.ids(p);
        p.view(seen);
        p.dispatch(steady_, {.lit = p.tex(lit), .last = p.tex(light.prev), .now = p.img(light.cur), .dst = p.img(ret), .part = part, .pad = 0}, p.groups(ret));
    });
    return ret;
}

bool Finish::hasTaa() {
    return taa_setting_.get();
}

ViewData Finish::shaken(const ViewData& view, u32 number) {
    // Halton's numbers, which fill a pixel evenly
    constexpr std::array<vec2f, 8> PLACES{{{1.0F / 2, 1.0F / 3},
                                           {1.0F / 4, 2.0F / 3},
                                           {3.0F / 4, 1.0F / 9},
                                           {1.0F / 8, 4.0F / 9},
                                           {5.0F / 8, 7.0F / 9},
                                           {3.0F / 8, 2.0F / 9},
                                           {7.0F / 8, 5.0F / 9},
                                           {1.0F / 16, 8.0F / 9}}};
    ViewData ret = view;
    ret.shake = PLACES.at(number % PLACES.size()) - 0.5F;
    const vec3f move{ret.shake * 2.0F / view.size, 0.0F};
    ret.view_proj = glm::translate(mat4f{1.0F}, move) * view.view_proj;
    ret.view_proj_inv = view.view_proj_inv * glm::translate(mat4f{1.0F}, -move);
    return ret;
}

GraphImage Finish::taa(Graph& g, const Taa& in) const {
    constexpr f32 REMEMBERED = 0.1F;  // Seconds after which most of the last pictures is gone
    const auto light = g.history("Taa", {.format = Fmt::RGBA16F, .extent = in.lit.extent()});
    const auto ret = g.image("TaaLit", {.format = DirectLight::LIT, .extent = in.lit.extent()});
    auto pass = g.compute("Taa");
    in.gbuffer.sample(pass);
    pass.sample(in.lit).sample(light.prev).write(light.cur).write(ret);
    pass.run([=, this, view = in.view, gbuffer = in.gbuffer, lit = in.lit, part = light.prev_valid ? GraphHistory::newPart(in.dt, REMEMBERED) : 1.0F](Pass& p) {
        ViewData seen = view;
        seen.gbuffer = gbuffer.ids(p);
        p.view(seen);
        p.dispatch(taa_, {.lit = p.tex(lit), .last = p.tex(light.prev), .now = p.img(light.cur), .dst = p.img(ret), .part = part}, p.groups(ret));
    });
    return ret;
}

void Finish::fog(Graph& g, const Lights& lights, const GraphImage& depth, const GraphImage& lit) const {
    if (const auto& fog = lights.view_.fog; fog.density <= 0.0F && fog.haze <= 0.0F && fog.edge_width <= 0.0F) {
        return;
    }
    auto pass = g.graphics("Fog").sample(depth).color(lit, Keep{});
    lights.sample(pass);
    pass.run([=, this](Pass& p) {
        ViewData view = lights.view(p);
        view.gbuffer.depth = p.tex(depth);
        p.view(view);
        p.bind(fog_);
        p.draw(3);
    });
}

GraphImage Finish::develop(Graph& g, const ViewData& view, const GraphImage& lit, const Grading& grading) const {
    // A pixel can only give so much to its surroundings, or a single spark would light up the whole picture for a moment.
    constexpr f32 LIMIT = 100.0F;
    const f32 exposure = view.exposure >= 0.0F && std::isfinite(view.exposure) ? view.exposure : 1.0F;
    std::optional<GraphImage> bloom;
    if (grading.bloom > 0.0F) {
        // As if the smallest mip had 16 pixels, so bloom is as wide in every size of the picture. The last mip only counts for as much as is missing.
        const f32 wanted = std::clamp(std::log2(std::min(view.visible.x, view.visible.y) / 16.0F), 1.0F, 10.0F);
        const auto mips = as<u32>(std::ceil(wanted));
        const f32 last = wanted - as<f32>(mips - 1);
        bloom = shrink(g, "Bloom", lit, mips, std::min(LIMIT / exposure, MOST_LIGHT), exposure);
        for (u32 mip = mips - 1; mip-- > 0;) {
            grow(g, "Bloom.Grow", *bloom, mip, share(grading.bloom_size) * (mip + 2 == mips ? last : 1.0F));
        }
        bloom = bloom->mip(0);
    }
    const auto table = tableOf(g, grading);

    const auto picture = g.image("Picture", {.format = PICTURE, .extent = vec2u{view.visible}});
    auto pass = g.graphics("Develop").sample(lit).color(picture, Discard{});
    for (const auto& image : {bloom, table}) {
        if (image) {
            pass.sample(*image);
        }
    }
    pass.run([=, this](Pass& p) {
        p.bind(develop_, {
                             .corner = vec2i{as<i32>(view.guard)},
                             .size = view.visible,
                             .lit = p.tex(lit),
                             .bloom = bloom ? p.tex(*bloom) : 0,
                             .table = table ? p.tex(*table) : 0,
                             .exposure = exposure,
                             .bloom_share = share(grading.bloom),
                             .bloom_limit = LIMIT,
                             .vignette = share(grading.vignette),
                         });
        p.draw(3);
    });
    return picture;
}

std::optional<GraphImage> Finish::tableOf(Graph& g, const Grading& grading) const {
    const auto wanted = grading.table();
    const auto neutral = Grading{}.table();
    if (wanted.white == neutral.white && wanted.contrast == neutral.contrast && wanted.shadows == neutral.shadows && wanted.saturation == neutral.saturation &&
        wanted.lights == neutral.lights) {
        return {};
    }
    // It is so small that it can be made for each picture.
    const auto table = g.image("Grading", {.format = Fmt::RGBA16F, .extent = {GRADING_STEPS * GRADING_STEPS, GRADING_STEPS}});
    g.compute("Grading").write(table).run([=, this](Pass& p) {
        auto constants = wanted;
        constants.dst = p.img(table);
        p.dispatch(grading_, constants, p.groups(table));
    });
    return table;
}

void Finish::outline(Graph& g, const GraphImage& mask, std::span<const Outline> outlines, f32 width, const GraphImage& picture) const {
    if (outlines.empty()) {
        return;
    }
    const auto count = as<u32>(std::min<usize>(outlines.size(), OUTLINE_NUMBERS));
    const auto data = Gpu::i().frame().alloc<OutlineData>(count);
    std::ranges::transform(outlines.first(count), data.cpu,
                           [](const Outline& outline) { return OutlineData{.line = outline.line.toLinear(), .hidden = outline.hidden.toLinear()}; });
    const f32 pixels = std::min(16.0F, std::max(0.0F, width));  // In this order, because the width can be no number.
    const auto reach = as<i32>(std::ceil(pixels));

    const auto near = g.image("OutlineNear", {.format = Fmt::RG8, .extent = mask.extent()});
    g.compute("Outline.Near").sample(mask).write(near).run([=, this](Pass& p) {
        p.dispatch(outline_near_, {.outlines = data.gpu, .count = count, .reach = reach, .mask = p.tex(mask), .dst = p.img(near)}, p.groups(near));
    });
    g.graphics("Outline").sample(mask).sample(near).color(picture, Keep{}).run([=, this](Pass& p) {
        p.bind(outline_, {
                             .outlines = data.gpu,
                             .corner = (vec2i{mask.extent()} - vec2i{picture.extent()}) / 2,
                             .count = count,
                             .reach = reach,
                             .mask = p.tex(mask),
                             .near = p.tex(near),
                             .width = pixels,
                             .pad = 0,
                         });
        p.draw(3);
    });
}

GraphImage Finish::antialias(Graph& g, const GraphImage& picture) const {
    if (!antialiasing_setting_.get()) {
        return picture;
    }
    const vec2u size = picture.extent();
    const auto edges = g.image("Edges", {.format = Fmt::R8, .extent = size});
    g.compute("Antialias.Edges").sample(picture).write(edges).run([=, this](Pass& p) {
        p.dispatch(edges_, {.picture = p.tex(picture), .dst = p.img(edges)}, p.groups(edges));
    });
    const auto shares = g.image("EdgeShares", {.format = Fmt::RGBA8, .extent = size});
    g.compute("Antialias.Shares").sample(edges).write(shares).run([=, this](Pass& p) {
        p.dispatch(edge_shares_, {.edges = p.tex(edges), .dst = p.img(shares)}, p.groups(shares));
    });
    const auto ret = g.image("Antialiased", {.format = PICTURE, .extent = size});
    g.graphics("Antialias").sample(picture).sample(shares).color(ret, Discard{}).run([=, this](Pass& p) {
        p.bind(antialias_, {.picture = p.tex(picture), .shares = p.tex(shares)});
        p.draw(3);
    });
    return ret;
}

GraphImage Finish::upscale(Graph& g, const GraphImage& picture, vec2u size) const {
    if (size == picture.extent()) {
        return picture;
    }
    const auto large = g.image("Upscaled", {.format = PICTURE, .extent = size});
    g.graphics("Upscale").sample(picture).color(large, Discard{}).run([=, this](Pass& p) {
        p.bind(upscale_, {.step = vec2f{picture.extent()} / vec2f{large.extent()}, .picture = p.tex(picture)});
        p.draw(3);
    });
    const auto sharp = g.image("Sharpened", {.format = PICTURE, .extent = size});
    g.graphics("Sharpen").sample(large).color(sharp, Discard{}).run([=, this](Pass& p) {
        p.bind(sharpen_, {.picture = p.tex(large), .amount = 0.5F});
        p.draw(3);
    });
    return sharp;
}

GraphImage Finish::blur(Graph& g, const GraphImage& picture, f32 radius) const {
    if (!(radius > 0.0F)) {
        return picture;
    }
    // Down and up again blurs with a variance of 3.5 pixels, and each further mip with 4 times as much. The last mip only counts for as much as
    // is missing.
    f32 variance = 3.5F;
    f32 left = radius * radius;
    u32 mips = 1;
    while (left > variance && mips < 10) {
        left -= variance;
        variance *= 4.0F;
        ++mips;
    }
    const f32 last = std::min(left / variance, 1.0F);
    const auto small = shrink(g, "Blur", picture, mips, 0.0F, 1.0F);
    for (u32 mip = mips - 1; mip-- > 0;) {
        grow(g, "Blur.Grow", small, mip, mip + 2 == mips ? last : 1.0F);
    }
    const auto ret = g.image("Blurred", {.format = PICTURE, .extent = picture.extent()});
    g.graphics("Blur.Picture").sample(picture).sample(small.mip(0)).color(ret, Discard{}).run([=, this](Pass& p) {
        p.bind(blur_, {.picture = p.tex(picture), .small = p.tex(small.mip(0)), .share = mips == 1 ? last : 1.0F});
        p.draw(3);
    });
    return ret;
}

GraphImage Finish::shrink(Graph& g, Literal name, const GraphImage& from, u32 mips, f32 limit, f32 exposure) const {
    // Larger than needed, so every mip has exactly half the size of the one before. Otherwise small things would flicker when they move.
    const u32 whole = 1U << (mips - 1);
    const vec2u half = (from.extent() + 1U) / 2U;
    const auto ret = g.image(name, {.format = Fmt::RGBA16F, .extent = (half + whole - 1U) / whole * whole, .mips = mips});
    for (u32 mip = 0; mip < mips; ++mip) {
        const auto src = mip == 0 ? from : ret.mip(mip - 1);
        const auto dst = ret.mip(mip);
        g.compute(name, mip).sample(src).write(dst).run([=, this](Pass& p) {
            p.dispatch(down_, {.src = p.tex(src), .dst = p.img(dst), .limit = mip == 0 ? limit : 0.0F, .exposure = mip == 0 ? exposure : 1.0F}, p.groups(dst));
        });
    }
    return ret;
}

void Finish::grow(Graph& g, Literal name, const GraphImage& mips, u32 mip, f32 part) const {
    const auto small = mips.mip(mip + 1);
    const auto dst = mips.mip(mip);
    g.compute(name, mip).sample(small).readWrite(dst).run(
        [=, this](Pass& p) { p.dispatch(up_, {.small = p.tex(small), .dst = p.img(dst), .share = part}, p.groups(dst)); });
}
}  // namespace mle
