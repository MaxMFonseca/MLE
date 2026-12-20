#include "LoadingScreen.h"

#include <cmath>

#include "mle/client/Client.h"

namespace showcase {
Result LoadingScreen::start() {
    tell();
    screen_ = UI::i().open("ui/loading");
    return Result::OK;
}

void LoadingScreen::update([[maybe_unused]] const FrameTime& time) {
    tell();
}

void LoadingScreen::tell() const {
    const auto* const loading = Client::i().loading();
    UI::i().set("loading", [&](lua::TableWriter& w) {
        w.put("scene", next_);
        w.put("part", loading != nullptr ? std::round(loading->progress() * 100.0F) / 100.0F : 1.0F);
    });
}
}  // namespace showcase
