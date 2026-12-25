#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "AssetHnd.h"

namespace mle {
/// Many assets at once, for a loading screen: see Loading::wait(), and never wait for one in a job. They stay loaded as long as the group does.
/// See Assets::group() and Assets::prepare().
class AssetGroup final {
  public:
    /// How much is done, from 0 to 1, also when something has failed. An empty group is done. It only goes back for a moment when the card is full.
    [[nodiscard]] f32 progress() const;
    /// The names that have led to nothing so far. The log says why.
    [[nodiscard]] std::vector<std::string> failed() const;

  private:
    friend class Assets;

    struct Entry {
        std::string name;
        bool is_known = false;  // What stands behind the name
        bool has_failed = false;
        std::vector<AssetHnd<Asset>> assets{};

        [[nodiscard]] AssetState state() const;
    };
    /// Jobs fill it.
    struct State {
        std::atomic<usize> next = 0;
        std::mutex mutex;  // For the entries
        std::vector<Entry> entries;
    };
    std::shared_ptr<State> state_;
};
}  // namespace mle
