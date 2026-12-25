#pragma once

#include <expected>
#include <memory>
#include <span>
#include <string>

#include "SoundFile.h"

namespace mle::audio {
/// Reads one kind of sound file.
class SoundDecoder {
  public:
    MLE_NO_COPY_MOVE(SoundDecoder)

    SoundDecoder() = default;
    virtual ~SoundDecoder() = default;

    /// Returns how many frames there were. Fewer when the file ends or is damaged.
    virtual usize read(std::span<i16> out) = 0;
    virtual bool seek(u64 frame) = 0;

    SoundInfo info;
};

/// Instead of a decoder there can be a text that says what is wrong with the file.
using OpenedDecoder = std::expected<std::unique_ptr<SoundDecoder>, std::string>;
OpenedDecoder openWav(ReadFn read);
OpenedDecoder openFlac(ReadFn read);
OpenedDecoder openMp3(ReadFn read);
OpenedDecoder openOgg(ReadFn read);
}  // namespace mle::audio
