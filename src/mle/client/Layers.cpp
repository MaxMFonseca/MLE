#include "Layers.h"

#include <algorithm>
#include <iterator>
#include <ranges>
#include <tuple>
#include <utility>

#include "GameClock.h"
#include "mle/core/Logger.h"
#include "mle/render/FramePacket.h"

namespace mle {
void Layers::open(std::unique_ptr<Layer> layer, std::unique_ptr<Layer> loading_screen) {
    MLE_CHECK(layer != nullptr);
    if (ended_) {
        return;
    }
    auto load = std::make_unique<Load>();
    load->layer = std::move(layer);
    if (loading_screen) {
        load->screen.push_back({.layer = std::move(loading_screen)});
    }
    error_.clear();
    std::swap(next_, load);  // The one before is destroyed after this, and its destructor may open another one.
}

void Layers::push(std::unique_ptr<Layer> layer) {
    MLE_CHECK(layer != nullptr);
    if (!ended_) {
        pushed_.push_back({.layer = std::move(layer)});
    }
}

void Layers::close(const Layer& layer) {
    const auto is_this = [&](const Open& open) { return open.layer.get() == &layer; };
    const auto is_lowest = [&](const std::vector<Open>& layers) { return !layers.empty() && is_this(layers.front()); };
    if (is_lowest(layers_) || is_lowest(visible())) {
        MLE_W("The lowest layer cannot be closed, only another one can take its place");
        return;
    }
    for (auto* layers : {&layers_, &visible(), &pushed_}) {
        for (Open& open : *layers | std::views::filter(is_this)) {
            open.closing = true;
        }
    }
}

bool Layers::changing() {
    const auto closing = [](const Open& open) { return open.closing; };
    return next_ || (!pushed_.empty() && !visible().empty()) || std::ranges::any_of(visible(), closing);
}

std::vector<Layers::Open>& Layers::visible() {
    return loading_ && !loading_->screen.empty() ? loading_->screen : layers_;
}

std::span<Layers::Open> Layers::running() {
    const std::span<Open> all = visible();
    for (usize i = all.size(); i-- > 1;) {
        if (all[i].layer->pausesGame()) {
            return all.subspan(i);
        }
    }
    return all;
}

bool Layers::moving() {
    return std::ranges::any_of(running(), [](const Open& open) { return open.layer->moving(); });
}

bool Layers::mayClose() {
    return std::ranges::all_of(visible() | std::views::reverse, [](const Open& open) { return open.layer->mayClose(); });
}

void Layers::simulate() {
    for (Open& open : running()) {
        ++open.steps;
        open.layer->simulate({.number = open.steps, .dt = GameClock::STEP_SECONDS, .time = as<f64>(open.steps) / as<f64>(GameClock::STEPS_PER_SECOND)});
    }
}

void Layers::update(const FrameTime& time) {
    for (const Open& open : running()) {
        open.layer->update(time);
    }
}

void Layers::draw(FramePacket& packet) {
    for (Open& open : visible()) {
        open.packet = packet.number;
        open.layer->draw(packet);
    }
}

void Layers::reload(const std::vector<std::string>& files) {
    for (const Open& open : layers_) {
        open.layer->reload(files);
    }
    if (loading_) {
        for (const Open& open : loading_->screen) {
            open.layer->reload(files);
        }
        std::ranges::copy(files, std::back_inserter(loading_->files));
    }
}

void Layers::change(u64 packet) {
    std::erase_if(gone_, [packet](const Open& open) { return open.packet < packet; });
    std::erase_if(cancelled_, [](const auto& load) { return load->job.done(); });
    stopClosing();
    startPushed();
    if (next_) {
        beginLoading();
    } else if (loading_ && loading_->job.done() && (loading_->result != Result::OK || loading_->loading.hasAssets())) {
        finishLoading();
    }
}

void Layers::stopClosing() {
    auto& layers = visible();
    for (usize i = layers.size(); i-- > 1;) {
        if (layers[i].closing) {
            layers[i].layer->stop();
            gone_.push_back(std::move(layers[i]));
            layers.erase(layers.begin() + as<isize>(i));
        }
    }
}

void Layers::startPushed() {
    auto& layers = visible();
    if (layers.empty()) {
        return;  // There is nothing below them. They are gone when the first screen comes.
    }
    // Those that they push themselves are for the next turn. The rest stays in the list meanwhile, where close() finds it.
    for (usize count = pushed_.size(); count > 0; --count) {
        Open open = std::move(pushed_.front());
        pushed_.erase(pushed_.begin());
        if (const Result res = open.closing ? Result::OK : start(layers, std::move(open), true); res != Result::OK) {
            fail(fmt::format("A layer cannot be shown on top of the others: {}", res));
        }
    }
}

void Layers::beginLoading() {
    cancelLoading();
    loading_ = std::exchange(next_, nullptr);
    for (Open& screen : std::exchange(loading_->screen, {})) {
        if (const Result res = start(loading_->screen, std::move(screen), true); res != Result::OK) {
            MLE_E("There is no loading screen: {}", res);
        }
    }
    loading_->job = Jobs::i().run({.name = "Load a layer", .prio = JobPrio::BACKGROUND}, [load = loading_.get()] {
        // There can be others before it, and meanwhile nobody wants it any more.
        load->result = load->loading.cancelled() ? Result::CANCELLED : load->layer->load(load->loading);
    });
}

void Layers::cancelLoading() {
    if (loading_) {
        MLE_I("The next layer is not wanted any more");
        loading_->loading.cancelled_ = true;
        stopScreen(*loading_);
        cancelled_.push_back(std::move(loading_));
    }
}

void Layers::finishLoading() {
    const auto load = std::exchange(loading_, nullptr);
    stopScreen(*load);
    if (load->result == Result::CANCELLED && !layers_.empty()) {
        MLE_I("The next layer does not want to be shown");
        return;
    }
    if (load->result != Result::OK) {
        const auto text = load->loading.text();
        fail(fmt::format("Loading failed{}: {}", text.empty() ? "" : fmt::format(" at \"{}\"", text), load->result));
        return;
    }

    auto old = std::exchange(layers_, {});
    for (const Open& open : old | std::views::reverse) {
        open.layer->stop();
    }
    const auto orphans = std::exchange(pushed_, {});  // They were meant for the top of those.
    begin_();
    const Result res = start(layers_, {.layer = std::move(load->layer)}, false);
    if (res == Result::OK) {
        MLE_I("The next layer has started after {:.2f} s", load->time.elapsedSec());
        std::ranges::move(old | std::views::reverse, std::back_inserter(gone_));
        if (!load->files.empty()) {
            layers_.front().layer->reload(load->files);
        }
        return;
    }

    begin_();
    if (!old.empty()) {
        std::ranges::move(old | std::views::drop(1) | std::views::reverse, std::back_inserter(gone_));
        std::ignore = start(layers_, std::move(old.front()), false);  // It pushes again what belongs on top of it.
    }
    fail(fmt::format("The next layer cannot start: {}", res));
}

Result Layers::start(std::vector<Open>& layers, Open open, bool load) {
    layers.push_back(std::move(open));  // First of all, so it can already close itself in there.
    Layer& layer = *layers.back().layer;
    const usize pushed = pushed_.size();
    Loading loading;
    Result res = load ? layer.load(loading) : Result::OK;
    if (res == Result::OK) {
        res = layer.start();
    }
    if (res != Result::OK) {
        std::ranges::move(pushed_ | std::views::drop(pushed), std::back_inserter(gone_));  // They were meant for the top of this one.
        pushed_.resize(pushed);
        gone_.push_back(std::move(layers.back()));
        layers.pop_back();
    }
    return res;
}

void Layers::stopAll(std::vector<Open>& layers) {
    for (Open& open : layers | std::views::reverse) {
        open.layer->stop();
        gone_.push_back(std::move(open));
    }
    layers.clear();
}

void Layers::stopScreen(Load& load) {
    if (!load.screen.empty()) {
        stopAll(load.screen);
        std::exchange(pushed_, {}).clear();
    }
}

void Layers::fail(const std::string& message) {
    MLE_E("{}", message);
    if (layers_.empty() && !next_ && !loading_) {
        error_ = message;
    } else if (!layers_.empty()) {
        layers_.front().layer->failed(message);
    }
}

void Layers::end() {
    ended_ = true;
    cancelLoading();
    for (const auto& load : cancelled_) {
        MLE_I("Waiting for a layer that still loads");
        Jobs::i().wait(load->job);
    }
    stopAll(layers_);
}

void Layers::clear() {
    next_.reset();
    std::exchange(pushed_, {}).clear();  // A destructor may close() another layer, which looks in here.
    cancelled_.clear();
    gone_.clear();
}
}  // namespace mle
