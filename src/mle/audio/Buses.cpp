#include "Buses.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <span>

#include "mle/core/Threads.h"

namespace mle::audio {
namespace {
constexpr f32 FADE_MS = 200.0F;

/// Half of the way sounds half as loud. That is 10 dB less.
f32 volumeToGain(f32 volume) {
    constexpr f32 EXPONENT = 1.661F;
    return std::pow(volume, EXPONENT);
}
}  // namespace

f32 decibelToGain(f32 db) {
    return std::pow(10.0F, db / 20.0F);
}

Buses::Buses(Mixer& mixer, const Report& report) :
    mixer_(mixer),
    report_(report) {
    define(buses_.emplace_back(), MASTER_NAME, {.volume = true});
    setTable({});
}

void Buses::define(Bus& bus, const std::string& name, const BusDef& def) {
    bus.name = name;
    bus.def = def;
    if (!def.volume) {
        bus.volume.reset();
    } else if (!bus.volume) {
        bus.volume = std::make_unique<CVar<f32>>("audio.volume." + name, 1.0F, "From 0 to 1, half of it sounds half as loud",
                                                 CVarOptions<f32>{.saved = true, .min = 0.0F, .max = 1.0F});
    }
}

void Buses::setTable(const BusTable& table) {
    for (auto& bus : std::span{buses_}.subspan(1)) {
        if (!table.buses.contains(bus.name)) {
            bus = {};
        }
    }
    for (const auto& [name, def] : table.buses) {
        auto it = std::ranges::find(buses_, name, &Bus::name);
        it = it != buses_.end() ? it : std::ranges::find(buses_, std::string{}, &Bus::name);
        define(it != buses_.end() ? *it : buses_.emplace_back(), name, def);
    }
    std::vector<BusId> parents;
    for (auto& bus : buses_) {
        bus.parent = find(bus.def.parent);
        bus.sent.reset();  // Everything new counts at once.
        parents.push_back(bus.parent);
    }
    mixer_.setParents(parents);
    mixer_.setCeiling(decibelToGain(table.master.limiter_db));

    const auto old = std::exchange(snapshots_, {});
    for (const auto& [name, effects] : table.snapshots) {
        const auto it = std::ranges::find(old, name, &Snapshot::name);
        auto& snapshot = snapshots_.emplace_back(name);
        snapshot.on = it != old.end() && it->on;
        for (const auto& [bus, effect] : effects) {
            snapshot.effects.emplace_back(find(bus), effect);
        }
    }
    update();
}

void Buses::setSnapshot(std::string_view name, bool on) {
    MLE_ASSERT_THREAD(MAIN);
    if (const auto it = std::ranges::find(snapshots_, name, &Snapshot::name); it != snapshots_.end()) {
        it->on = on;
        return;
    }
    std::vector<std::string> names;
    std::ranges::transform(snapshots_, std::back_inserter(names), &Snapshot::name);
    report_.unknown("snapshot", name, names);
}

BusId Buses::find(std::string_view name) const {
    const auto it = std::ranges::find(buses_, name, &Bus::name);
    return it == buses_.end() ? MASTER : as<BusId>(it - buses_.begin());
}

void Buses::update() {
    std::array<BusCI, MAX_BUSES> next{};
    for (usize id = 0; id < buses_.size(); ++id) {
        next[id].gain = decibelToGain(buses_[id].def.gain_db);
    }
    for (const auto& snapshot : snapshots_) {
        for (const auto& [id, effect] : snapshot.effects) {
            if (snapshot.on) {
                next[id].gain *= decibelToGain(effect.gain_db);
                next[id].lowpass_hz = std::min(next[id].lowpass_hz, effect.lowpass_hz);
                next[id].paused = next[id].paused || effect.pause;
            }
        }
    }
    for (usize id = 0; id < buses_.size(); ++id) {
        const f32 volume = id == MASTER && muted_ ? 0.0F : buses_[id].volume ? buses_[id].volume->get() : 1.0F;
        buses_[id].own_gain = volume > 0.0F ? next[id].gain : 0.0F;
        next[id].gain *= volumeToGain(volume);
        if (buses_[id].sent != next[id]) {
            mixer_.setBus(as<BusId>(id), next[id], buses_[id].sent ? FADE_MS : 0.0F);
            buses_[id].sent = next[id];
        }
    }
    for (usize id = 0; id < buses_.size(); ++id) {
        auto& bus = buses_[id];
        bus.gain = buses_[MASTER].own_gain;
        bus.paused = next[MASTER].paused;
        bus.is_protected = false;
        for (usize up = id; up != MASTER; up = buses_[up].parent) {
            bus.gain *= buses_[up].own_gain;
            bus.paused = bus.paused || next[up].paused;
            bus.is_protected = bus.is_protected || buses_[up].def.is_protected;
        }
    }
}
}  // namespace mle::audio
