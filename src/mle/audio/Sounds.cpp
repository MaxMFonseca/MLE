#include "Sounds.h"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <span>
#include <utility>

namespace mle::audio {
namespace {
constexpr u64 PART_FRAMES = 1024;
}  // namespace

f32 Sounds::Entry::level(u64 frame) const {
    const u64 part = frame / PART_FRAMES;
    return part < levels_.size() ? levels_[part] : 0.0F;
}

void Sounds::Entry::measure() {
    const usize size = PART_FRAMES * sound_->info.channels;
    for (std::span<const i16> rest = sound_->samples; !rest.empty(); rest = rest.subspan(std::min(size, rest.size()))) {
        const auto part = rest.first(std::min(size, rest.size()));
        f32 sum = 0.0F;
        for (const i16 sample : part) {
            const f32 x = as<f32>(sample) / 32'768.0F;
            sum += x * x;
        }
        levels_.push_back(std::sqrt(sum / as<f32>(part.size())));
    }
    for (usize i = levels_.size(); i > 1; --i) {
        levels_[i - 2] = std::max(levels_[i - 2], levels_[i - 1]);
    }
}

Sounds::~Sounds() {
    closing_ = true;
    for (const auto& load : std::views::values(loads_)) {
        Jobs::i().wait(load.job);
    }
}

const Sounds::Entry& Sounds::get(const std::string& name) {
    const auto [it, is_new] = entries_.try_emplace(name, name);
    if (is_new) {
        reload(name);
    }
    return it->second;
}

void Sounds::reload(const std::string& name) {
    if (!entries_.contains(name)) {
        return;
    }
    auto result = std::make_shared<Entry>(name);
    const auto load = [this, result] {
        if (closing_) {
            return;
        }
        auto read_r = openSoundFile(result->name_);
        if (!read_r.has_value()) {
            return;
        }
        if (auto sound_r = SoundFile::load(result->name_, std::move(*read_r)); sound_r.has_value()) {
            result->sound_ = std::make_unique<const Sound>(std::move(*sound_r));
            result->measure();
        }
    };
    // A second change while the first one still loads: only the newest counts, and it comes after the other one.
    auto& [job, newest] = loads_[name];
    job = Jobs::i().run({.name = "Load a sound", .prio = JobPrio::BACKGROUND, .after = {job}}, load);
    newest = std::move(result);
}

void Sounds::update() {
    std::erase_if(loads_, [this](const auto& load) {
        const auto& [name, loading] = load;
        if (!loading.job.done()) {
            return false;
        }
        // The log says what is wrong with a file. Until it is right again, the old sound is better than none.
        if (loading.result->sound_) {
            auto& entry = entries_.at(name);
            std::swap(entry.sound_, loading.result->sound_);
            entry.levels_ = std::move(loading.result->levels_);
            mixer_.retire(std::move(loading.result->sound_));
        }
        return true;
    });
}
}  // namespace mle::audio
