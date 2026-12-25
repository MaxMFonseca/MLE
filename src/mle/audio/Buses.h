#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Mixer.h"
#include "Report.h"
#include "Tables.h"
#include "mle/core/CVar.h"

namespace mle::audio {
/// Everything that changes the loudness of a bus: the mix, the volumes of the player, and snapshots.
class Buses final {
  public:
    MLE_NO_COPY_MOVE(Buses)

    struct Bus {
        std::string name{};  ///< Empty when nobody uses this place any more.
        BusDef def{};
        BusId parent = MASTER;
        std::unique_ptr<CVar<f32>> volume{};
        std::optional<BusCI> sent{};
        f32 own_gain = 1.0F;

        // Together with the buses above it, since the last update().
        f32 gain = 1.0F;  ///< Without the volumes of the player, who shall not decide which sounds are important. Only 0 counts.
        bool paused = false;
        bool is_protected = false;
    };

    Buses(Mixer& mixer, const Report& report);
    ~Buses() = default;

    /// A bus keeps its id while its name is in the table.
    void setTable(const BusTable& table);
    void setSnapshot(std::string_view name, bool on);
    void setMuted(bool muted) { muted_ = muted; }
    void update();

    /// The master when there is none with this name.
    [[nodiscard]] BusId find(std::string_view name) const;
    [[nodiscard]] const Bus& operator[](BusId id) const { return buses_[id]; }
    [[nodiscard]] const std::vector<Bus>& all() const { return buses_; }

  private:
    struct Snapshot {
        std::string name;
        std::vector<std::pair<BusId, BusEffect>> effects;
        bool on = false;
    };

    void define(Bus& bus, const std::string& name, const BusDef& def);

  private:
    Mixer& mixer_;
    const Report& report_;
    std::vector<Bus> buses_;  // Their ids are the places in here. The master is the first one.
    std::vector<Snapshot> snapshots_;
    bool muted_ = false;
};

[[nodiscard]] f32 decibelToGain(f32 db);
}  // namespace mle::audio
