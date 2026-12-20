#pragma once

#include <cmath>
#include <map>
#include <numbers>

#include "TestUtils.h"
#include "mle/audio/Mixer.h"
#include "mle/audio/Streams.h"
#include "mle/core/Assert.h"
#include "mle/core/Logger.h"

// Sounds to try things out with, and ways to look at what comes out.
namespace mle::audio {
constexpr usize BLOCKS = BLOCK;   ///< To write 10 * BLOCKS.
constexpr usize LATENCY = BLOCK;  ///< The limiter gives back every block one block later.

/// A sound without loop points of its own. f(frame, channel) gives its samples.
Sound makeSound(const SoundInfo& info, const auto& f) {
    Sound sound{.info = info, .samples = std::vector<i16>(info.frames * info.channels)};
    if (sound.info.loop_end == 0) {
        sound.info.loop_end = info.frames;
    }
    for (usize i = 0; i < sound.samples.size(); ++i) {
        sound.samples[i] = as<i16>(f(i / info.channels, as<u32>(i % info.channels)));
    }
    return sound;
}

/// Every sample says which frame it is.
inline i16 numbered(u64 frame, u32 channel) {
    return as<i16>((frame * 2 + channel) % 20'011);
}

/// What comes out of it is the gain.
inline Sound steady(u64 frames, f32 value = 0.5F) {
    return {.info = {.frames = frames, .loop_end = frames}, .samples = std::vector<i16>(frames, as<i16>(value * 32'768.0F))};
}
/// Ten seconds of it. With a low rate these are only a few samples, which keeps the tests quick.
inline Sound longSteady(f32 value = 0.5F) {
    auto sound = steady(10'000, value);
    sound.info.rate = 1'000;
    return sound;
}

inline Sound tone(f64 hz, u32 rate, u64 frames, f64 volume = 0.5) {
    return makeSound({.rate = rate, .frames = frames},
                     [=](u64 frame, u32) { return as<i16>(std::lround(volume * 32'767.0 * std::sin(2.0 * std::numbers::pi * hz * as<f64>(frame) / rate))); });
}

struct Output {
    std::vector<f32> left;
    std::vector<f32> right;
};

/// The next frames, in pieces of a size that a sound card could ask for.
inline Output render(Mixer& mixer, usize frames, usize piece = 441) {
    Output ret;
    std::vector<f32> part;
    while (ret.left.size() < frames) {
        part.resize(2 * std::min(piece, frames - ret.left.size()));
        mixer.render(part);
        for (usize i = 0; i < part.size(); i += 2) {
            ret.left.push_back(part[i]);
            ret.right.push_back(part[i + 1]);
        }
    }
    return ret;
}

inline f32 biggestStep(std::span<const f32> samples) {
    f32 ret = 0.0F;
    for (usize i = 1; i < samples.size(); ++i) {
        ret = std::max(ret, std::abs(samples[i] - samples[i - 1]));
    }
    return ret;
}

inline f32 peak(std::span<const f32> samples) {
    f32 ret = 0.0F;
    for (const f32 sample : samples) {
        ret = std::max(ret, std::abs(sample));
    }
    return ret;
}

struct ToneLevel {
    f64 volume = 0.0;
    f64 rest_db = 0.0;  ///< Everything else, compared to the tone.
};

/// Finds a tone of a known frequency and measures it and everything else.
inline ToneLevel measureTone(std::span<const f32> samples, f64 hz, f64 rate = MIX_RATE) {
    f64 ss = 0.0;
    f64 sc = 0.0;
    f64 cc = 0.0;
    f64 xs = 0.0;
    f64 xc = 0.0;
    for (usize i = 0; i < samples.size(); ++i) {
        const f64 angle = 2.0 * std::numbers::pi * hz * as<f64>(i) / rate;
        const f64 s = std::sin(angle);
        const f64 c = std::cos(angle);
        ss += s * s;
        sc += s * c;
        cc += c * c;
        xs += samples[i] * s;
        xc += samples[i] * c;
    }
    const f64 det = (ss * cc) - (sc * sc);
    const f64 a = ((xs * cc) - (xc * sc)) / det;
    const f64 b = ((xc * ss) - (xs * sc)) / det;
    f64 tone_power = 0.0;
    f64 rest_power = 0.0;
    for (usize i = 0; i < samples.size(); ++i) {
        const f64 angle = 2.0 * std::numbers::pi * hz * as<f64>(i) / rate;
        const f64 expected = (a * std::sin(angle)) + (b * std::cos(angle));
        tone_power += expected * expected;
        rest_power += (samples[i] - expected) * (samples[i] - expected);
    }
    return {.volume = std::hypot(a, b), .rest_db = 10.0 * std::log10(rest_power / tone_power)};
}

/// Keeps the terminal readable while a test makes hundreds of mistakes.
class Quiet final {
  public:
    MLE_NO_COPY_MOVE(Quiet)

    Quiet() { spdlog::set_level(spdlog::level::off); }
    ~Quiet() { spdlog::set_level(level_); }

  private:
    spdlog::level::level_enum level_ = spdlog::get_level();
};

/// Files that are only in memory.
class MemoryFiles final {
  public:
    MLE_NO_COPY_MOVE(MemoryFiles)

    MemoryFiles() = default;
    ~MemoryFiles() = default;

    void add(const std::string& name, const Sound& sound, SoundCodec codec = SoundCodec::PCM16) {
        files_[name] = unwrap(SoundFile::encode(sound.info, codec, sound.samples));
    }

    /// While this is set, every read of every file fails.
    std::atomic<bool> broken = false;

    OpenFn open() {
        return [this](const std::string& name) -> Expected<ReadFn> {
            const auto it = files_.find(name);
            if (it == files_.end()) {
                return std::unexpected(Result::FAILED_TO_OPEN);
            }
            return read(it->second);
        };
    }

    ReadFn read(const Bytes& bytes) {
        return [this, &bytes](u64 offset, std::span<u8> out) {
            const usize count = broken || offset >= bytes.size() ? 0 : std::min(out.size(), bytes.size() - as<usize>(offset));
            std::copy_n(bytes.data() + (count > 0 ? offset : 0), count, out.data());
            return count;
        };
    }

  private:
    std::map<std::string, Bytes> files_;
};
}  // namespace mle::audio
