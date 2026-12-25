#include "Dsp.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace mle::audio {
void Ramp::go(f32 to, f32 ms) {
    const f32 length = std::max(1.0F, toFrames(ms));
    if (to == to_ && length >= framesLeft()) {
        return;
    }
    // The way down of POWER begins slowly. With something new in every update it would never get anywhere.
    way_ = framesLeft() > 0.0F ? Shape::LINEAR : shape_;
    from_ = value_;
    to_ = to;
    at_ = 0.0F;
    length_ = length;
}

f32 Ramp::advance(u32 frames) {
    at_ += as<f32>(frames);
    if (at_ >= length_) {
        at_ = length_;
        value_ = to_;
        return value_;
    }
    f32 x = at_ / length_;
    if (way_ == Shape::POWER) {
        constexpr f32 QUARTER = std::numbers::pi_v<f32> / 2.0F;
        x = to_ > from_ ? std::sin(x * QUARTER) : 1.0F - std::cos(x * QUARTER);
    }
    value_ = from_ + ((to_ - from_) * x);
    return value_;
}

void LowPass::go(f32 hz, f32 ms) {
    constexpr f32 MIN_HZ = 20.0F;
    octaves_.go(std::log2(std::clamp(hz, MIN_HZ, OFF_HZ) / OFF_HZ), ms);
}

void LowPass::process(StereoBlock& block) {
    const bool was_on = on_;
    const f32 octaves = octaves_.advance(BLOCK);
    on_ = octaves < 0.0F;
    if (!was_on && !on_) {
        return;
    }
    // A state variable filter after Andrew Simper. Its frequency can change all the time without a click.
    const f32 g = std::tan(std::numbers::pi_v<f32> * OFF_HZ * std::exp2(octaves) / as<f32>(MIX_RATE));
    const f32 a1 = 1.0F / (1.0F + (g * (g + std::numbers::sqrt2_v<f32>)));
    const f32 a2 = g * a1;
    const f32 a3 = g * a2;
    // The first and the last block fade between the sound with and without the filter.
    const f32 wet_first = was_on ? 1.0F : 0.0F;
    const f32 wet_step = ((on_ ? 1.0F : 0.0F) - wet_first) / as<f32>(BLOCK);
    for (usize side = 0; side < block.size(); ++side) {
        f32 low = low_[side];
        f32 band = band_[side];
        for (u32 i = 0; i < BLOCK; ++i) {
            const f32 in = block[side][i];
            const f32 v3 = in - low;
            const f32 v1 = (a1 * band) + (a2 * v3);
            const f32 v2 = low + (a2 * band) + (a3 * v3);
            band = (2.0F * v1) - band;
            low = (2.0F * v2) - low;
            block[side][i] = in + ((v2 - in) * (wet_first + (wet_step * as<f32>(i))));
        }
        constexpr f32 INAUDIBLE = 1e-7F;
        const bool audible = on_ && (std::abs(low) > INAUDIBLE || std::abs(band) > INAUDIBLE);
        low_[side] = audible ? low : 0.0F;
        band_[side] = audible ? band : 0.0F;
    }
}

void Limiter::process(StereoBlock& block) {
    constexpr f32 RELEASE_MS = 200.0F;
    const f32 release = as<f32>(BLOCK) / toFrames(RELEASE_MS);

    f32 peak = 0.0F;
    for (const auto& side : block) {
        peak = std::accumulate(side.begin(), side.end(), peak, [](f32 a, f32 b) { return std::max(a, std::abs(b)); });
    }
    const f32 allowed = peak > ceiling_ ? ceiling_ / peak : 1.0F;
    f32 end = std::min({allowed_, allowed, gain_ + ((1.0F - gain_) * release)});
    // Otherwise it would come closer to 1 for ever, and a quiet sound would never be exact again.
    constexpr f32 EXACT = 0.9999F;
    if (end > EXACT && allowed_ == 1.0F && allowed == 1.0F) {
        end = 1.0F;
    }

    const f32 step = (end - gain_) / as<f32>(BLOCK);
    for (usize side = 0; side < block.size(); ++side) {
        for (u32 i = 0; i < BLOCK; ++i) {
            const f32 late = late_[side][i];
            late_[side][i] = block[side][i];
            block[side][i] = late * (gain_ + (step * as<f32>(i)));
        }
    }
    gain_ = end;
    allowed_ = allowed;
}

Resampler::Resampler() {
    // A sinc under a Kaiser window. With these numbers a sound of 44100 Hz keeps 80 dB between it and its errors up to 15000 Hz.
    constexpr f64 CUTOFF = 0.94;
    constexpr f64 BETA = 8.0;
    const auto bessel = [](f64 x) {
        f64 sum = 1.0;
        f64 term = 1.0;
        for (int i = 1; i < 32; ++i) {
            term *= (x / (2.0 * i)) * (x / (2.0 * i));
            sum += term;
        }
        return sum;
    };
    for (u32 speed = 0; speed < SPEEDS; ++speed) {
        const f64 cutoff = CUTOFF / std::exp2(speed / 2.0);
        for (u32 phase = 0; phase <= PHASES; ++phase) {
            std::array<f64, TAPS> row{};
            for (u32 tap = 0; tap < TAPS; ++tap) {
                const f64 distance = as<f64>(tap) - BEFORE - (as<f64>(phase) / PHASES);
                const f64 x = std::numbers::pi * cutoff * distance;
                const f64 edge = distance / (TAPS / 2.0);
                row[tap] = (x == 0.0 ? 1.0 : std::sin(x) / x) * bessel(BETA * std::sqrt(std::max(0.0, 1.0 - (edge * edge))));
            }
            const f64 sum = std::accumulate(row.begin(), row.end(), 0.0);
            std::ranges::transform(row, tables_[speed][phase].begin(), [sum](f64 weight) { return as<f32>(weight / sum); });
        }
    }
}

void Resampler::aim(f64 first, f64 step, u32 frames) {
    frames_ = frames;
    // The faster a sound plays, the more of its high notes would come back as low ones. So they are taken away.
    const auto& table = tables_[as<usize>(std::clamp(2.0 * std::log2(step), 0.0, SPEEDS - 1.0))];
    // Places with 32 bits after the point, that is much faster than with f64.
    constexpr f64 ONE = 1ULL << 32U;
    const u64 fixed_step = as<u64>(step * ONE);
    u64 place = as<u64>(first * ONE);
    for (u32 i = 0; i < frames; ++i, place += fixed_step) {
        const u64 phase = (place & 0xFFFF'FFFFU) * PHASES;
        const f32 x = as<f32>(as<u32>(phase)) / as<f32>(ONE);
        const auto& a = table[phase >> 32U];
        const auto& b = table[(phase >> 32U) + 1];
        places_[i].at = as<u32>(place >> 32U);
        for (u32 tap = 0; tap < TAPS; ++tap) {
            places_[i].weights[tap] = a[tap] + ((b[tap] - a[tap]) * x);
        }
    }
}

void Resampler::read(const f32* in, f32* out) const {
#pragma clang fp reassociate(on)  // Otherwise the samples of a sum have to be added one after another.
    for (u32 i = 0; i < frames_; ++i) {
        const auto& [at, weights] = places_[i];
        const f32* samples = in + at;
        f32 sum = 0.0F;
        for (u32 tap = 0; tap < TAPS; ++tap) {
            sum += samples[tap] * weights[tap];
        }
        out[i] = sum;
    }
}
}  // namespace mle::audio
