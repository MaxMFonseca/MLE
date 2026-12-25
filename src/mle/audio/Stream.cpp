#include "Stream.h"

#include <algorithm>

#include "mle/core/Assert.h"
#include "mle/core/Logger.h"

namespace mle::audio {
namespace {
constexpr u64 RING_FRAMES = 1ULL << 17U;  // 2.7 seconds at 48000 Hz, and 2 MB with 8 channels
constexpr u64 PART_FRAMES = 1ULL << 12U;

std::string describe(const SoundInfo& info) {
    return fmt::format("{} Hz, {} channel(s), {} frames, loop {} to {}", info.rate, info.channels, info.frames, info.loop_start, info.loop_end);
}
}  // namespace

Stream::Stream(CI ci) :
    ci_(std::move(ci)),
    end_(ci_.start),
    released_(ci_.start) {
    MLE_CHECK(!ci_.files.empty(), "a stream needs a file");
}

std::span<const i16> Stream::samples(u64 time) const {
    const u64 at = time % RING_FRAMES;
    const u64 count = std::min(end() - time, RING_FRAMES - at);
    return {&ring_[at * info_.channels], count * info_.channels};
}

bool Stream::fill(const OpenFn& open) {
    if (state_.load(std::memory_order_relaxed) == State::OPENING) {
        state_.store(openFiles(open) ? State::OPEN : State::FAILED, std::memory_order_release);
        return true;
    }
    const u64 end = end_.load(std::memory_order_relaxed);
    if (failed() || complete() || RING_FRAMES - (end - released_.load(std::memory_order_acquire)) < PART_FRAMES) {
        return false;
    }

    const u64 first = ci_.loop ? info_.loopedFrame(end) : end;
    const u64 last = ci_.loop ? info_.loop_end : info_.frames;
    if (first >= last) {
        complete_.store(true, std::memory_order_release);
        return false;
    }
    const u64 count = std::min(PART_FRAMES, last - first);
    u32 channel = 0;
    for (const auto& file : files_) {
        const u32 channels = file->info().channels;
        part_.resize(count * channels);
        if (isError(file->read(first, part_))) {
            std::ranges::fill(part_, 0);
        }
        for (u64 i = 0; i < count; ++i) {
            std::copy_n(&part_[i * channels], channels, &ring_[((end + i) % RING_FRAMES * info_.channels) + channel]);
        }
        channel += channels;
    }
    end_.store(end + count, std::memory_order_release);
    return true;
}

bool Stream::openFiles(const OpenFn& open) {
    for (const auto& name : ci_.files) {
        auto read_r = open(name);
        if (!read_r.has_value()) {
            return false;
        }
        auto file_r = SoundFile::open(name, std::move(*read_r));
        if (!file_r.has_value()) {
            return false;
        }
        files_.push_back(std::move(*file_r));
    }

    info_ = files_.front()->info();
    if (files_.size() > 1) {
        const auto first = describe(info_);
        for (usize i = 0; i < files_.size(); ++i) {
            const auto& info = files_[i]->info();
            if (!info.stems.empty()) {
                MLE_E("{} has stems of its own, so it cannot be one of several files", ci_.files[i]);
                return false;
            }
            if (const auto other = describe(info); other != first) {
                MLE_E("{} and {} cannot be stems of the same music, because they are not equal: the first one has {}, the other one {}", ci_.files[0],
                      ci_.files[i], first, other);
                return false;
            }
        }
        info_.stems = ci_.files;
        info_.channels *= as<u32>(files_.size());
    }
    if (info_.channels > SoundInfo::MAX_CHANNELS) {
        MLE_E("{} and the other stems have {} channels together, only {} are possible", ci_.files[0], info_.channels, SoundInfo::MAX_CHANNELS);
        return false;
    }
    if (ci_.loop && info_.loop_end - info_.loop_start < PART_FRAMES) {
        MLE_E("{} has a loop of {} frames, but one that is read while it plays needs {} at least", ci_.files[0], info_.loop_end - info_.loop_start,
              PART_FRAMES);
        return false;
    }
    ring_.resize(RING_FRAMES * info_.channels);
    return true;
}
}  // namespace mle::audio
