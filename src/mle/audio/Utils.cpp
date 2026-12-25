#include "Utils.h"

#include <dr_wav.h>

#include <algorithm>

#include "mle/core/Files.h"
#include "mle/core/Logger.h"

namespace mle {
Expected<WavData> loadWavFile(std::string_view name) {
    const auto bytes_r = Files::i().read(name);
    if (!bytes_r) {
        return std::unexpected(bytes_r.error());
    }
    drwav wav{};
    if (!drwav_init_memory(&wav, bytes_r->data(), bytes_r->size(), nullptr)) {
        MLE_E("This is no WAV file: {}", name);
        return std::unexpected(Result::CORRUPTED);
    }
    // The file may promise more than it has. No format has more than two samples in a byte.
    const u64 samples = std::min<u64>(wav.totalPCMFrameCount * wav.channels, bytes_r->size() * 2);
    WavData ret{.samples = std::vector<f32>(as<usize>(samples)), .channels = wav.channels, .sample_rate = wav.sampleRate};
    const u64 frames = drwav_read_pcm_frames_f32(&wav, samples / wav.channels, ret.samples.data());
    drwav_uninit(&wav);
    if (frames == 0) {
        MLE_E("Failed to read samples from WAV file: {}", name);
        return std::unexpected(Result::CORRUPTED);
    }
    ret.samples.resize(as<usize>(frames * ret.channels));
    return ret;
}
}  // namespace mle
