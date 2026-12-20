#include <algorithm>
#include <array>
#include <cstring>

#include "SoundDecoder.h"
#include "mle/external/Miniaudio.h"

namespace mle::audio {
namespace {
/// Reads a file from front to back in larger parts, because decoders ask for a few bytes at a time.
class Cursor final {
  public:
    explicit Cursor(ReadFn read) :
        read_(std::move(read)) {}

    usize read(std::span<u8> out) {
        usize done = 0;
        while (done < out.size()) {
            if (at_ < start_ || at_ >= start_ + size_) {
                start_ = at_;
                size_ = read_(start_, buffer_);
                if (size_ == 0) {
                    break;
                }
            }
            const usize count = std::min<usize>(out.size() - done, start_ + size_ - at_);
            std::memcpy(out.data() + done, buffer_.data() + (at_ - start_), count);
            done += count;
            at_ += count;
        }
        return done;
    }
    void seek(u64 offset) { at_ = offset; }
    [[nodiscard]] u64 at() const { return at_; }

  private:
    ReadFn read_;
    Bytes buffer_ = Bytes(64UZ * 1024);
    u64 start_ = 0;  // Where the buffer is in the file.
    usize size_ = 0;
    u64 at_ = 0;
};

class MiniaudioDecoder final : public SoundDecoder {
  public:
    MLE_NO_COPY_MOVE(MiniaudioDecoder)

    explicit MiniaudioDecoder(ReadFn read) :
        file_(std::move(read)) {}
    ~MiniaudioDecoder() override {
        if (open_) {
            ma_decoder_uninit(&decoder_);
        }
    }

    static OpenedDecoder open(ReadFn read, ma_encoding_format format) {
        auto ret = std::make_unique<MiniaudioDecoder>(std::move(read));
        auto config = ma_decoder_config_init(ma_format_s16, 0, 0);
        config.encodingFormat = format;
        ret->open_ = ma_decoder_init(onRead, onSeek, &ret->file_, &config, &ret->decoder_) == MA_SUCCESS;
        ma_uint64 frames = 0;
        if (!ret->open_ || ma_decoder_get_data_format(&ret->decoder_, nullptr, &ret->info.channels, &ret->info.rate, nullptr, 0) != MA_SUCCESS ||
            ma_decoder_get_length_in_pcm_frames(&ret->decoder_, &frames) != MA_SUCCESS) {
            return std::unexpected("is damaged, or uses something of its format that miniaudio does not know");
        }
        ret->info.frames = frames;
        return ret;
    }

    usize read(std::span<i16> out) override {
        ma_uint64 count = 0;
        ma_decoder_read_pcm_frames(&decoder_, out.data(), out.size() / info.channels, &count);
        return as<usize>(count);
    }
    bool seek(u64 frame) override { return ma_decoder_seek_to_pcm_frame(&decoder_, frame) == MA_SUCCESS; }

  private:
    static ma_result onRead(ma_decoder* decoder, void* out, size_t size, size_t* count) {
        *count = as<Cursor*>(decoder->pUserData)->read({as<u8*>(out), size});
        return *count > 0 || size == 0 ? MA_SUCCESS : MA_AT_END;
    }
    static ma_result onSeek(ma_decoder* decoder, ma_int64 offset, ma_seek_origin origin) {
        auto& file = *as<Cursor*>(decoder->pUserData);
        const i64 to = origin == ma_seek_origin_current ? as<i64>(file.at()) + offset : offset;
        if (origin == ma_seek_origin_end || to < 0) {
            return MA_BAD_SEEK;
        }
        file.seek(as<u64>(to));
        return MA_SUCCESS;
    }

    Cursor file_;
    ma_decoder decoder_{};
    bool open_ = false;
};

/// Sound editors write a loop into the chunk "smpl", which miniaudio skips. Returns its start and its end, or zeros without one.
std::array<u64, 2> readLoop(ReadFn& read) {
    // Name, size, seven numbers, how many loops there are, one more, then the first loop: two numbers, its first and its last frame.
    std::array<u32, 15> chunk{};
    constexpr u32 MAX_CHUNKS = 100;  // A damaged file can have millions of empty ones.
    u64 at = 12;
    for (u32 i = 0; i < MAX_CHUNKS; ++i, at += 8ULL + chunk[1] + (chunk[1] % 2)) {
        const usize count = read(at, {rAs<u8*>(chunk.data()), sizeof(chunk)});
        if (count == sizeof(chunk) && std::memcmp(chunk.data(), "smpl", 4) == 0 && chunk[9] > 0) {
            return {chunk[13], chunk[14] + 1ULL};
        }
        if (count < 8) {
            break;
        }
    }
    return {};
}
}  // namespace

OpenedDecoder openWav(ReadFn read) {
    const auto [start, end] = readLoop(read);
    auto ret = MiniaudioDecoder::open(std::move(read), ma_encoding_format_wav);
    if (ret && start < end && end <= (*ret)->info.frames) {
        (*ret)->info.loop_start = start;
        (*ret)->info.loop_end = end;
    }
    return ret;
}

OpenedDecoder openFlac(ReadFn read) {
    return MiniaudioDecoder::open(std::move(read), ma_encoding_format_flac);
}

OpenedDecoder openMp3(ReadFn read) {
    return MiniaudioDecoder::open(std::move(read), ma_encoding_format_mp3);
}
}  // namespace mle::audio
