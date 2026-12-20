#include "Drawing.h"

#include <algorithm>
#include <utility>

#include "Images.h"
#include "mle/assets/Assets.h"
#include "mle/assets/Texture.h"
#include "mle/gpu/Gpu.h"
#include "mle/graph/Graph.h"
#include "mle/render/FramePacket.h"
#include "mle/scene/Scene.h"

namespace mle::ui {
namespace {
struct PaintedFrame {
    Frame frame;
};
}  // namespace

UiPass::UiPass(Fmt format) :
    pipeline_(Pipelines::i().add<UiPC>(
        GraphicsCI{.name = "UI", .vert = "mle/shaders/ui.vert", .frag = "mle/shaders/ui.frag", .colors = {format}, .blend = Blend::PREMULTIPLIED})) {
}

void UiPass::add(Graph& g, const FramePacket& packet, GraphImage target) {
    const auto* const scene = packet.find<SceneView>();
    const auto* const camera = scene != nullptr ? &scene->camera : nullptr;
    if (const auto* const painted = packet.find<PaintedFrame>()) {
        draw(g, painted->frame, target, camera, packet.alpha);
    }
    if (const auto* const frame = packet.find<Frame>()) {
        draw(g, *frame, target, camera, packet.alpha);
    }
}

void UiPass::draw(Graph& g, const Frame& frame, GraphImage target, const Moving<Camera>* camera, f32 alpha) {
    if (frame.quads.empty()) {
        return;
    }
    auto& memory = Gpu::i().frame();
    const auto quads = memory.alloc<UiQuad>(frame.quads.size());
    const auto clips = memory.alloc<UiClip>(frame.clips.size() + 1);
    std::ranges::copy(frame.clips, clips.cpu);
    const auto places = memory.alloc<UiShift>(frame.places.size() + 1);  // The first one is not used.
    for (usize i = 0; camera != nullptr && i < frame.places.size(); ++i) {
        places.cpu[i + 1] = {frame.places[i].shift(*camera, alpha, frame.size)};
    }
    const TexId letters = frame.letters != nullptr ? frame.letters->tex() : 0;
    u32 count = 0;
    for (const UiQuad& quad : frame.quads) {
        const bool has_picture = quad.kind == UI_PICTURE && frame.pictures[quad.picture].state() != AssetState::LOADING;
        const TexId picture = has_picture ? frame.pictures[quad.picture]->tex() : 0;
        if ((quad.place != 0 && camera == nullptr) || (quad.kind == UI_PICTURE && picture == 0) || (quad.kind == UI_LETTER && letters == 0)) {
            continue;  // Still on its way
        }
        UiQuad& to = quads.cpu[count++];
        to = quad;
        to.picture = picture;
    }
    const UiPC pc{.quads = quads.gpu, .clips = clips.gpu, .places = places.gpu, .size = frame.size, .letters = letters, .pad = 0};
    g.graphics("UI").color(target, Keep{}).run([=, this](Pass& p) {
        p.bind(pipeline_, pc);
        p.draw(count * 6);
    });
}

Drawing::Drawing(const Painting::CI& ci) :
    ci_(ci),
    painting_(ci) {
    constexpr vec2u SIZE{Letters::SIZE};
    if (auto image_r = Gpu::i().upload(ImageCI{.name = "UI.Letters", .format = Fmt::R8, .extent = SIZE}, Bytes(usize{SIZE.x} * SIZE.y))) {
        letters_ = std::move(*image_r);
    }
    painting_.frame().letters = letters_.get();
}

void Drawing::paint(const Stage& stage, vec2f size, f32 pixels) {
    static u64 versions = 0;  // Packets go on when there is another UI.
    painting_.paint(stage.parts(), size, pixels);
    Frame& frame = painting_.frame();
    frame.version = ++versions;
    std::vector<TextureHnd> pictures;
    for (const u32 image : painting_.images()) {
        pictures.push_back(Assets::i().texture(ci_.images->name(image)));
    }
    frame.pictures = std::move(pictures);  // Now, so that none goes that is still there.
}

void Drawing::makeLetters() {
    for (auto& [field, corner] : painting_.letters().takeNew()) {
        jobs_.run(JobPrio::NORMAL, [image = letters_, field = std::move(field), corner] {
            Bytes pixels = field.make();
            if (image != nullptr && !pixels.empty()) {
                std::ignore = Gpu::i().upload(*image, ImagePart{.offset = corner, .extent = field.size}, std::move(pixels));
            }
        });
    }
}

void Drawing::draw(FramePacket& packet, Painter& painter) {
    makeLetters();
    Frame& painted = packet.reuse<PaintedFrame>().frame;
    painted.quads.assign(painter.frame().quads.begin(), painter.frame().quads.end());
    painted.places.assign(painter.frame().places.begin(), painter.frame().places.end());
    painted.size = painter.frame().size;
    painted.letters = letters_.get();
    painter.clear();
    if (auto& frame = packet.reuse<Frame>(); frame.version != painting_.frame().version) {
        frame = painting_.frame();
    }
    packet.draw(pass_, PassPlace::BEFORE_UI);
}
}  // namespace mle::ui
