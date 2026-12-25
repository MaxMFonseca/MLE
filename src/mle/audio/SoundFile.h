#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "mle/core/Result.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace mle {
namespace audio {
class SoundDecoder;
}  // namespace audio

/// Reads a part of a file: fills `out` with the bytes from `offset` on and returns how many there were. Fewer mean its end, or that the disk failed.
using ReadFn = std::move_only_function<usize(u64 offset, std::span<u8> out)>;
/// Opens a file by its name, like "sounds/hurt_01.wav", or logs why it cannot. The sound engine opens no file in another way. For any thread.
using OpenFn = std::function<Expected<ReadFn>(const std::string& name)>;
/// Opens a file of the game.
Expected<ReadFn> openSoundFile(const std::string& name);

/// How our own sound files store samples.
enum class SoundCodec : u8 {
    PCM16,  ///< Exact. For short sounds.
    QOA,    ///< A fifth of the size, with a little noise. For music.
};

struct SoundInfo {
    static constexpr u32 MAX_CHANNELS = 8;

    u32 rate = 48'000;  ///< Frames per second. A frame is one sample of every channel.
    u32 channels = 1;   ///< All stems together.
    u64 frames = 0;
    u64 loop_start = 0;                ///< A loop goes on here after the last frame before loop_end.
    u64 loop_end = 0;                  ///< 0 when writing a file: at the end.
    std::vector<std::string> stems{};  ///< Names of the parts that are mixed separately. Each has 1 or 2 channels, all the same. Empty: only one part.

    [[nodiscard]] u32 stemCount() const { return std::max<u32>(1, as<u32>(stems.size())); }
    /// The frame in the file after this many frames, when it goes round between the loop points.
    [[nodiscard]] u64 loopedFrame(u64 time) const { return time < loop_end ? time : loop_start + ((time - loop_end) % (loop_end - loop_start)); }
};

/// A whole sound in memory.
struct Sound {
    SoundInfo info;
    std::vector<i16> samples{};  ///< The channels of a frame are next to each other.
};

/// A sound file that is read in parts: our own format, WAV, FLAC, MP3 or OGG. What is wrong with a file is in the log.
/// Any thread may use one, but only one at a time.
class SoundFile final {
  public:
    MLE_NO_COPY_MOVE(SoundFile)

    /// The name is only for messages. The first bytes decide what kind of file it is.
    [[nodiscard]] static Expected<std::unique_ptr<SoundFile>> open(std::string name, ReadFn read);
    /// All of a short sound. UNSUPPORTED when it is longer than ten minutes.
    [[nodiscard]] static Expected<Sound> load(std::string name, ReadFn read);
    /// The bytes of a file in our own format. `samples` are as in Sound.
    [[nodiscard]] static Expected<Bytes> encode(const SoundInfo& info, SoundCodec codec, std::span<const i16> samples);

    ~SoundFile();

    [[nodiscard]] const SoundInfo& info() const;

    /// Fills `out` with the frames from `first` on, which have to be in the file. CORRUPTED when it is damaged there or ends too early.
    Result read(u64 first, std::span<i16> out);

  private:
    SoundFile(std::string name, std::unique_ptr<audio::SoundDecoder> decoder);

  private:
    std::string name_;
    std::unique_ptr<audio::SoundDecoder> decoder_;
    u64 at_ = 0;  // The frame that the decoder gives next.
    bool reported_ = false;
};
using SoundFileHnd = std::unique_ptr<SoundFile>;
}  // namespace mle
