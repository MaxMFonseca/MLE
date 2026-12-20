#pragma once

#include <array>

#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

// The parts that the mixer is made of. None of them allocates or waits.
namespace mle::audio {
constexpr u32 MIX_RATE = 48'000;  ///< Frames per second of everything behind the voices. Always stereo.
constexpr u32 BLOCK = 64;         ///< Frames that are mixed together. Gains go evenly from the start to the end of a block.

using StereoBlock = std::array<std::array<f32, BLOCK>, 2>;

constexpr f32 toFrames(f32 ms) {
    return ms * as<f32>(MIX_RATE) / 1000.0F;
}

/// A value on its way to another one.
class Ramp final {
  public:
    enum class Shape : u8 {
        LINEAR,
        POWER,  ///< While one goes up and another one down, both together stay equally loud. For fades between sounds. A change on the way is LINEAR.
    };

    explicit Ramp(f32 value = 1.0F, Shape shape = Shape::LINEAR) :
        shape_(shape),
        from_(value),
        to_(value),
        value_(value) {}

    void set(f32 value) { *this = Ramp{value, shape_}; }
    /// When it is on its way there already, this can only make it faster.
    void go(f32 to, f32 ms);
    f32 advance(u32 frames);

    [[nodiscard]] f32 value() const { return value_; }
    [[nodiscard]] f32 target() const { return to_; }
    [[nodiscard]] f32 framesLeft() const { return length_ - at_; }

  private:
    Shape shape_;
    Shape way_ = Shape::LINEAR;  // The one it has right now
    f32 from_;
    f32 to_;
    f32 value_;
    f32 at_ = 0.0F;
    f32 length_ = 0.0F;
};

/// Takes away what is above a frequency, 12 dB per octave.
class LowPass final {
  public:
    static constexpr f32 OFF_HZ = 20'000.0F;

    void go(f32 hz, f32 ms);
    void process(StereoBlock& block);
    /// Nothing comes out any more when nothing goes in.
    [[nodiscard]] bool silent() const { return low_ == std::array<f32, 2>{} && band_ == std::array<f32, 2>{}; }

  private:
    Ramp octaves_;  // From OFF_HZ down.
    bool on_ = false;
    std::array<f32, 2> low_{};
    std::array<f32, 2> band_{};
};

/// Makes loud moments quieter, so that no sample is above the ceiling. It is one block late, because the gain has to be down before a peak comes.
class Limiter final {
  public:
    void setCeiling(f32 ceiling) { ceiling_ = ceiling; }
    void process(StereoBlock& block);

  private:
    StereoBlock late_{};
    f32 ceiling_ = 1.0F;
    f32 allowed_ = 1.0F;  // The highest gain that late_ can have.
    f32 gain_ = 1.0F;     // At the start of late_.
};

/// Reads a sound at places between its samples.
class Resampler final {
  public:
    static constexpr u32 TAPS = 16;
    static constexpr u32 BEFORE = (TAPS / 2) - 1;  ///< Samples that are needed before a place, and one more after it.

    Resampler();

    /// The places for the next read(): `first` is between 0 and 1, then one every `step`.
    void aim(f64 first, f64 step, u32 frames);
    /// Place 0 is at in[BEFORE].
    void read(const f32* in, f32* out) const;

  private:
    using Weights = std::array<f32, TAPS>;
    struct Place {
        u32 at = 0;
        Weights weights{};
    };

    static constexpr u32 PHASES = 256;
    static constexpr u32 SPEEDS = 7;  // From one sample per place to eight, half an octave apart.
    std::array<std::array<Weights, PHASES + 1>, SPEEDS> tables_{};
    std::array<Place, BLOCK> places_{};
    u32 frames_ = 0;
};
}  // namespace mle::audio
