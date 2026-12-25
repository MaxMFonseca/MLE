#include "Audio.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <thread>

#include "Device.h"
#include "Tables.h"
#include "mle/core/Profiler.h"
#include "mle/core/Threads.h"

namespace mle {
void Audio::init(const CI& ci) {
    mixer_.update();  // The volumes of the player count from the first moment on.
    if (ci.device) {
        thread_ = std::jthread{[this](const std::stop_token& stop) { run(stop); }};
    }
}

void Audio::shutdown() {
    if (thread_.joinable() && mixer_.meter(audio::MASTER).peak > 0.0F) {  // Without a fade it would end in the middle of a wave, and that is a click.
        auto ci = buses_[audio::MASTER].sent.value_or(audio::BusCI{});
        ci.gain = 0.0F;
        mixer_.setBus(audio::MASTER, ci, 20.0F);
        mixer_.update();
        std::this_thread::sleep_for(std::chrono::milliseconds{120});  // A sound card first plays what it already has.
    }
    thread_ = {};
}

void Audio::setLua(Lua* lua) {
    report_.lua = lua;
    if (lua != nullptr) {
        readTables();
    }
}

void Audio::readTables() {
    const auto tables = audio::Tables::read(*report_.lua);
    buses_.setTable(tables.buses);
    events_.setTable(tables.events);
    music_.setTable(tables.tracks);
}

void Audio::reload(std::span<const std::string> files) {
    constexpr std::array TABLES{"audio/buses.lua", "audio/events.lua", "audio/music.lua"};
    if (report_.lua != nullptr && std::ranges::find_first_of(files, TABLES) != files.end()) {
        readTables();
    }
    for (const auto& file : files) {
        sounds_.reload(file);
    }
    music_.reload(files);
}

void Audio::update(f32 dt) {
    MLE_ASSERT_THREAD(MAIN);
    MLE_PERF_SCOPE("Audio");
    buses_.setMuted(in_background_ && mute_in_background_.get());
    buses_.update();
    sounds_.update();
    events_.update(dt, listener_);
    music_.update(dt);
    mixer_.update();
}

void Audio::render(std::span<f32> out) {
    MLE_CHECK(!thread_.joinable(), "the sound card takes what is played");
    constexpr usize PART = 9'600;  // The streams read 2.7 seconds ahead. These are 0.1.
    for (; !out.empty(); out = out.subspan(std::min(PART, out.size()))) {
        while (streams_.fill()) {
        }
        mixer_.render(out.first(std::min(PART, out.size())));
    }
}

std::vector<audio::BusInfo> Audio::buses() const {
    std::vector<audio::BusInfo> ret;
    const auto& all = buses_.all();
    for (usize id = 0; id < all.size(); ++id) {
        if (!all[id].name.empty()) {
            ret.push_back({.name = all[id].name,
                           .parent = id == audio::MASTER ? std::string_view{} : std::string_view{all[all[id].parent].name},
                           .meter = mixer_.meter(as<audio::BusId>(id))});
        }
    }
    return ret;
}

void Audio::run(const std::stop_token& stop) {
    using namespace std::chrono_literals;
    threads::setCurrent(ThreadRole::AUDIO, "Audio");
    audio::Device device{mixer_};
    while (!stop.stop_requested()) {
        device.update(audio::Device::Clock::now());
        if (!streams_.fill()) {
            streams_.wait(20ms);
        }
    }
}
}  // namespace mle
