#include "Marks.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

#include "mle/assets/Texture.h"
#include "mle/finish/Finish.h"
#include "mle/gpu/Gpu.h"

namespace mle {
namespace {
/// Whether anything of it can be seen
bool isThere(const GroundMark& mark, f32 alpha) {
    const vec2f pos = mark.pos.at(alpha);
    const bool is_finite = std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(mark.angle) && std::isfinite(mark.size.x) &&
                           std::isfinite(mark.size.y) && std::isfinite(mark.sector) && std::isfinite(mark.fill.at(alpha)) && std::isfinite(mark.z);
    const bool has_picture = mark.shape != GroundMark::Shape::PICTURE || mark.picture.ready();
    return is_finite && has_picture && mark.size.x > 0.0F && mark.color.a > 0.0F;
}

MarkData toData(const GroundMark& mark, f32 alpha) {
    return {.color = mark.color.toLinear(),
            .pos = mark.pos.at(alpha),
            .front = {std::sin(mark.angle), -std::cos(mark.angle)},
            .size = glm::max(mark.size, 0.0F),
            .edge = {std::sin(std::clamp(mark.sector * 0.5F, 0.0F, std::numbers::pi_v<f32>)),
                     std::cos(std::clamp(mark.sector * 0.5F, 0.0F, std::numbers::pi_v<f32>))},
            .z = mark.z,
            .fill = std::clamp(mark.fill.at(alpha), 0.0F, 1.0F),
            .shape = as<u32>(std::to_underlying(mark.shape)),
            .picture = mark.shape == GroundMark::Shape::PICTURE ? mark.picture->tex() : 0,
            .is_premultiplied = mark.shape == GroundMark::Shape::PICTURE && mark.picture->info().premultiplied ? 1U : 0U};
}
}  // namespace

Marks::Marks() :
    paint_(pipeline("Marks.Paint", "mle/shaders/mark_paint.frag", GBuffer::ALBEDO, Blend::ALPHA_ON_COLOR, false)),
    warning_(pipeline("Marks.Warning", "mle/shaders/mark_warning.frag", Finish::PICTURE, Blend::PREMULTIPLIED, true)) {
}

GraphicsPipeline<MarksPC> Marks::pipeline(const char* name, const char* frag, Fmt format, Blend blend, bool is_warning) {
    return Pipelines::i().add<MarksPC>({.name = name,
                                        .vert = "mle/shaders/mark.vert",
                                        .frag = frag,
                                        .constants = {{"IS_WARNING", is_warning ? 1.0 : 0.0}},
                                        .colors = {format},
                                        .blend = blend});
}

void Marks::collect(std::span<const GroundMark> marks, f32 alpha) {
    sorted_.clear();
    paints_ = warnings_ = 0;
    for (const GroundMark& mark : marks) {
        if (isThere(mark, alpha)) {
            sorted_.push_back(&mark);
            ++(mark.is_warning ? warnings_ : paints_);
        }
    }
    if (sorted_.empty()) {
        return;
    }
    // Of the same order, the later one is above. They are all in one list, so their addresses say which one that is.
    std::ranges::sort(sorted_, {}, [](const GroundMark* mark) { return std::tuple{mark->is_warning, mark->order, mark}; });
    const auto memory = Gpu::i().frame().alloc<MarkData>(sorted_.size());
    std::ranges::transform(sorted_, memory.cpu, [&](const GroundMark* mark) { return toData(*mark, alpha); });
    data_ = memory.gpu;
}

void Marks::paint(Graph& g, const ViewData& view, const GBuffer& gbuffer, const GraphImage& ground_depth) const {
    if (paints_ == 0) {
        return;
    }
    g.graphics("Marks.Paint").color(gbuffer.albedo, Keep{}).sample(ground_depth).run([this, view, ground_depth](Pass& p) {
        p.view(view);
        p.bind(paint_, {.marks = data_, .depth = 0, .ground_depth = p.tex(ground_depth)});
        p.draw(6, paints_);
    });
}

void Marks::warn(Graph& g, const ViewData& view, const GraphImage& depth, const GraphImage& ground_depth, const GraphImage& picture) const {
    g.graphics("Marks.Warning").color(picture, Keep{}).sample(depth).sample(ground_depth).run([=, this](Pass& p) {
        p.view(view);
        p.bind(warning_, {.marks = data_, .depth = p.tex(depth), .ground_depth = p.tex(ground_depth)});
        p.draw(6, warnings_, 0, paints_);
    });
}
}  // namespace mle
