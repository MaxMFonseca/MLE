#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Mixer.h"
#include "mle/core/Jobs.h"

namespace mle::audio {
/// The files of all events, each one completely in memory. Jobs read them.
class Sounds final {
  public:
    MLE_NO_COPY_MOVE(Sounds)

    class Entry final {
      public:
        explicit Entry(std::string name) :
            name_(std::move(name)) {}

        [[nodiscard]] const std::string& name() const { return name_; }
        /// Null while it is loading, and when the file is missing or damaged.
        [[nodiscard]] const Sound* sound() const { return sound_.get(); }
        /// The loudest moment (RMS) that is still to come after this frame, compared to a sound that cannot be any louder.
        [[nodiscard]] f32 level(u64 frame) const;

      private:
        friend class Sounds;
        void measure();

        std::string name_;
        std::unique_ptr<const Sound> sound_;
        std::vector<f32> levels_;  // One for each small part of the sound
    };

    explicit Sounds(Mixer& mixer) :
        mixer_(mixer) {}
    /// Waits for the files that are being read right now, because Files can be the next to go. The others are not read any more.
    ~Sounds();

    /// Begins to load it, the first time that somebody asks. It never goes away.
    const Entry& get(const std::string& name);
    /// For a file that has changed. Its voices may go on with the old sound.
    void reload(const std::string& name);

    /// Takes what is loaded.
    void update();

  private:
    struct Load {
        JobHnd job;
        std::shared_ptr<Entry> result;  // Belongs to the job until that is done.
    };

    Mixer& mixer_;
    std::map<std::string, Entry> entries_;
    std::map<std::string, Load> loads_;
    std::atomic<bool> closing_ = false;
};
}  // namespace mle::audio
