#include "PerfLayer.h"

#include "mle/client/Client.h"
#include "mle/core/Profiler.h"
#include "mle/renderer/Renderer.h"
#include "mle/ui/Entt.h"
#include "mle/ui/renderable/Text.h"

namespace mle::client {
void PerfLayer::init() {
    toggle_key_listener_ = std::make_unique<KeyListener>([this]() { toggle(); }, Key::F3, KeyState::PRESSED);
    toggle_key_listener_->listen();

    ui_.setRoot("mle/ui/perf_layer");
}

void PerfLayer::toggle() {
    enabled_ = !enabled_;
}

void PerfLayer::shutdown() {
    ui_.clear();
};

void PerfLayer::setText(std::string_view side, const std::string& text) {
    if (auto e_r = ui_.getE(std::array<const std::string_view, 2>{side, "text"}); e_r.has_value()) {
        e_r->apply("text", Client::i().lua().createObject(text));
    }
}

void PerfLayer::update(const UpdateTiming& /*timing*/) {
    if (!enabled_) {
        return;
    }
    // Twice a second: numbers that change faster cannot be read.
    if (refresh_sw_.elapsedMSFloat() > 500) {
        refresh_sw_.reset();

        std::string text;
        for (const auto& thread : Profiler::i().rows()) {
            text += thread.name + "\n";
            for (const auto& row : thread.rows) {
                text += fmt::format("{}{}: {:.2f} ms, worst {:.2f}\n", std::string((row.depth + 1) * 4, ' '), row.name, row.avg_ms, row.worst_ms);
            }
        }
        setText("left", text);
        setText("right", Renderer::i().vk().makePerfString());
    }
    ui_.update();
}

ImageRef PerfLayer::render(const RenderTiming& /*timing*/) {
    if (!enabled_) {
        return nullptr;
    }
    return ui_.render();
}

void PerfLayer::renderTo(ImageRef target, const RenderTiming& /*timing*/) {
    if (!enabled_) {
        return;
    }
    auto* ui_img = ui_.render();
    if (ui_img != nullptr) {
        target->blend(Renderer::i().frameRenderer().cmd(), *ui_img, 1, {}, {0, 0, as<int>(ui_img->getExtent().x), as<int>(ui_img->getExtent().y)});
    }
}
}  // namespace mle::client
