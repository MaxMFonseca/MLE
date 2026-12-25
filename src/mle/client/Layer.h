#pragma once

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "mle/assets/AssetGroup.h"
#include "mle/core/Result.h"
#include "mle/utils/Utils.h"

namespace mle {
struct FramePacket;

/// One step of the simulation.
struct Step {
    u64 number = 0;  ///< From 1, for each layer.
    f32 dt = 0.0F;   ///< Seconds, always 1/60.
    f64 time = 0.0;  ///< Seconds of all steps of this layer until now, with this one.
};

/// One turn of the main loop.
struct FrameTime {
    f32 dt = 0.0F;  ///< Real seconds since the last one, and at most 0.25: after a hitch nothing jumps.
};

/// How far a layer is with its load(). The loading screen reads it from Client::loading(). Any thread.
class Loading final {
  public:
    MLE_NO_COPY_MOVE(Loading)
    Loading() = default;
    ~Loading() = default;

    /// The part that begins now, and how much was done before it, 0 to 1.
    void step(std::string text, f32 progress) {
        std::scoped_lock lock(mutex_);
        text_ = std::move(text);
        progress_ = progress;
    }
    /// The layer only starts when all of these are there, or have failed. That is after load(), because nothing arrives without frames, and load()
    /// may keep the only thread that could bring them. For a layer that open() does not load on a worker, nobody waits. Call it after the last step().
    void wait(AssetGroup assets) {
        std::scoped_lock lock(mutex_);
        assets_.push_back(std::move(assets));
    }
    /// Nobody wants the layer any more, or the player closes the game. Look at it often: the game cannot end before load() has returned.
    [[nodiscard]] bool cancelled() const { return cancelled_.load(std::memory_order_relaxed); }

    [[nodiscard]] std::string text() const {
        std::scoped_lock lock(mutex_);
        return text_;
    }
    /// What wait() is for is the rest after the last step().
    [[nodiscard]] f32 progress() const {
        std::scoped_lock lock(mutex_);
        return progress_ + ((1.0F - progress_) * ofAssets());
    }

  private:
    friend class Layers;

    /// Without any there is no rest.
    [[nodiscard]] f32 ofAssets() const {
        f32 sum = 0.0F;
        std::ranges::for_each(assets_, [&](const AssetGroup& group) { sum += group.progress(); });
        return sum / std::max(as<f32>(assets_.size()), 1.0F);
    }
    [[nodiscard]] bool hasAssets() const {
        std::scoped_lock lock(mutex_);
        return std::ranges::all_of(assets_, [](const AssetGroup& group) { return group.progress() == 1.0F; });
    }

    std::atomic<bool> cancelled_ = false;
    mutable std::mutex mutex_;
    std::string text_;
    f32 progress_ = 0.0F;
    std::vector<AssetGroup> assets_;
};

/// One screen of a game: the menu, the world. Client::open() shows one, and Client::push() lays another one on top.
/// Everything runs on the main thread, except load().
class Layer {
  public:
    MLE_NO_COPY_MOVE(Layer)

    Layer() = default;
    /// Comes after the last picture with this layer in it.
    virtual ~Layer() = default;

    /// The slow part, on a worker: files, maps. The screen before this one stays until it is done. Lua, the input and all else that belongs to the
    /// main thread is for start(), or for a job in the lane MAIN. Returns when all jobs that it has started are done. For models and pictures there is
    /// Loading::wait().
    virtual Result load([[maybe_unused]] Loading& loading) { return Result::OK; }
    /// It is shown from now on, and what belongs on top of it, like a HUD, comes from here with Client::push(). When it cannot start, that is gone too. The
    /// layer before it has already heard stop() then, and starts once more.
    virtual Result start() { return Result::OK; }
    /// The end, once after each start() that has worked. When it returns, the jobs of this layer have to be done.
    virtual void stop() {}

    virtual void simulate([[maybe_unused]] const Step& step) {}
    /// Once in each turn: the camera, menus, data for the UI.
    virtual void update([[maybe_unused]] const FrameTime& time) {}
    /// Puts everything that the picture needs into the packet, and no pointers. Once in each turn, and the render thread takes the newest. For what
    /// happens only once there is PacketQueue, and for drawing something of its own GamePass.
    virtual void draw([[maybe_unused]] FramePacket& packet) {}

    /// For a layer on top of others: nobody gets steps while it is open, and those below are drawn, but not updated. So they get no input either.
    [[nodiscard]] virtual bool pausesGame() const { return false; }
    /// While it says yes, there is one update() for each picture of the screen, and not only 60 per second.
    [[nodiscard]] virtual bool moving() const { return false; }

    /// These files are new, gone or have changed, and these modules of Lua have run again because of that. Assets load again by themselves.
    virtual void reload([[maybe_unused]] const std::vector<std::string>& files) {}
    /// The player wants to close the window. Say no to ask about unsaved changes first, and stop with Client::requestStop() later.
    virtual bool mayClose() { return true; }
    /// Another layer could not load or start, and this one goes on. The message is already in the log.
    virtual void failed([[maybe_unused]] const std::string& message) {}
};
}  // namespace mle
