#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Layer.h"
#include "mle/core/Jobs.h"
#include "mle/utils/Stopwatch.h"

namespace mle {
/// The layers of the client: what is open, what is on its way in and what is on its way out. Whatever a layer asks for happens in change(), when none
/// of them runs. So they can ask for everything at any time, also in start(), stop() and their destructors.
class Layers final {
  public:
    MLE_NO_COPY_MOVE(Layers)

    /// begin() is called when a screen has ended and before the next one starts.
    explicit Layers(std::function<void()> begin) :
        begin_(std::move(begin)) {}
    ~Layers() = default;

    // For the game, see Client.

    void open(std::unique_ptr<Layer> layer, std::unique_ptr<Layer> loading_screen);
    void push(std::unique_ptr<Layer> layer);
    void close(const Layer& layer);
    [[nodiscard]] const Loading* loading() const { return loading_ ? &loading_->loading : nullptr; }

    // For the main loop

    /// A screen has started.
    [[nodiscard]] bool any() const { return !layers_.empty(); }
    /// change() will do something that a layer has asked for.
    [[nodiscard]] bool changing();
    [[nodiscard]] bool pauseGame() { return running().size() < visible().size(); }
    [[nodiscard]] bool moving();
    [[nodiscard]] bool mayClose();
    void simulate();
    void update(const FrameTime& time);
    void draw(FramePacket& packet);
    void reload(const std::vector<std::string>& files);

    /// Does what was asked for since the last call. The render thread is at this packet and uses none before it any more.
    void change(u64 packet);
    /// Why there is nothing to show: the first layer of the game has failed.
    [[nodiscard]] const std::string& error() const { return error_; }

    /// Stops everything and waits until nothing loads any more. The layers are still there, because others may use them.
    void end();
    /// Destroys them.
    void clear();

  private:
    struct Open {
        std::unique_ptr<Layer> layer;
        u64 steps = 0;
        u64 packet = 0;  // The last one it was drawn into
        bool closing = false;
    };
    struct Load {
        std::unique_ptr<Layer> layer;
        std::vector<Open> screen;  // One or none
        Loading loading;
        std::vector<std::string> files;     // They have changed, and load() may have read them before.
        Result result = Result::NOT_READY;  // Written by the job
        JobHnd job;
        Stopwatch time;
    };

    /// What is drawn, from the bottom to the top. Whatever is pushed belongs on top of it.
    [[nodiscard]] std::vector<Open>& visible();
    /// Those that are not under one that pauses the game.
    [[nodiscard]] std::span<Open> running();

    void stopClosing();
    void startPushed();
    void beginLoading();
    void cancelLoading();
    void finishLoading();

    /// Puts it on top of them. When it cannot start, it is gone. The small ones, which open() has not loaded on a worker, are loaded right here.
    Result start(std::vector<Open>& layers, Open open, bool load);
    void stopAll(std::vector<Open>& layers);
    /// And what it has pushed goes with it.
    void stopScreen(Load& load);
    void fail(const std::string& message);

  private:
    std::function<void()> begin_;

    std::vector<Open> layers_;  // The screen, and on top of it what was pushed
    std::vector<Open> pushed_;
    std::unique_ptr<Load> next_;
    std::unique_ptr<Load> loading_;

    std::vector<std::unique_ptr<Load>> cancelled_;  // Until their load() returns
    std::vector<Open> gone_;                        // Stopped, but still in a packet
    std::string error_;
    bool ended_ = false;
};
}  // namespace mle
