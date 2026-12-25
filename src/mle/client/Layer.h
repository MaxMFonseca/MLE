#pragma once

#include <string>
#include <vector>

#include "SimulationClock.h"
#include "mle/utils/Utils.h"

namespace mle::client {
/// One screen of a game: the menu, the world. Everything here runs on the main thread.
class Layer {
  public:
    MLE_NO_COPY_MOVE(Layer)

    Layer() = default;
    virtual ~Layer() = default;

    virtual void init() {}
    virtual void shutdown() {}

    virtual void update([[maybe_unused]] const UpdateTiming& timing) {}

    /// These files are new, gone or have changed, and these modules of Lua have run again because of that. Assets load again by themselves.
    virtual void reload([[maybe_unused]] const std::vector<std::string>& files) {}
    /// The player wants to close the window. Say no to ask about unsaved changes first, and stop with Client::requestStop() later.
    virtual bool mayClose() { return true; }
};
}  // namespace mle::client
