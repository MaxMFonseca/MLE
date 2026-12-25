#pragma once

#include <AL/al.h>

#include <cmath>
#include <string_view>
#include <vector>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"

namespace mle {
struct WavData {
    std::vector<f32> samples;
    u32 channels = 0;
    u32 sample_rate = 0;
};

/// A file of Files: "sounds/ui_select_01.wav"
Expected<WavData> loadWavFile(std::string_view name);

constexpr f32 dbToLinear(float db) {
    return std::pow(10.0F, db / 20.0F);
}

inline f32 linearToDb(float g) {
    if (g <= 0.000001F) {
        return -120.0F;
    }
    return 20.0F * std::log10(g);
}

}  // namespace mle
