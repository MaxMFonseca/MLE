#include "SoundFile.h"

#include <array>
#include <bit>
#include <cstring>
#include <expected>
#include <limits>
#include <string_view>

#include "SoundDecoder.h"
#include "mle/core/Assert.h"
#include "mle/core/Files.h"
#include "mle/core/Logger.h"

#define QOA_NO_STDIO
#include <qoa.h>

namespace mle {
namespace {
constexpr u64 UNKNOWN = std::numeric_limits<u64>::max();

/// Our own format: this, the names of the stems with a zero after each, then samples from the next multiple of 16 on.
/// PCM16 is one frame after the other. QOA is a row of QOA frames, all of the same size except the last, so any place is found without a table.
struct Header {
    static constexpr std::array<char, 4> MAGIC{'M', 'L', 'E', 'A'};
    static constexpr u16 VERSION = 1;

    std::array<char, 4> magic = MAGIC;
    u16 version = VERSION;
    SoundCodec codec{};
    u8 channels = 0;
    u32 rate = 0;
    u32 names_size = 0;
    u64 frames = 0;
    u64 loop_start = 0;
    u64 loop_end = 0;
};
static_assert(sizeof(Header) == 40 && std::endian::native == std::endian::little);

constexpr usize MAX_NAME_SIZE = 63;

u64 dataOffset(u64 names_size) {
    constexpr u64 ALIGNMENT = 16;
    return (sizeof(Header) + names_size + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
}

/// Bytes of a QOA frame with so many frames of sound.
u32 qoaSize(u32 channels, u32 frames) {
    const u32 slices = (frames + QOA_SLICE_LEN - 1) / QOA_SLICE_LEN;
    return QOA_FRAME_SIZE(channels, slices);
}

/// What is wrong, or nothing.
std::string findMistake(const SoundInfo& info) {
    constexpr u32 MIN_RATE = 1'000;
    constexpr u32 MAX_RATE = 384'000;
    constexpr u64 MAX_FRAMES = 1ULL << 40U;
    if (info.rate < MIN_RATE || info.rate > MAX_RATE) {
        return fmt::format("{} frames per second, only {} to {} are possible", info.rate, MIN_RATE, MAX_RATE);
    }
    const u32 stems = info.stemCount();
    if (info.channels == 0 || info.channels > SoundInfo::MAX_CHANNELS || info.channels % stems != 0 || info.channels / stems > 2) {
        return fmt::format("{} channels in {} stem(s), only 1 or 2 per stem are possible, and {} together", info.channels, stems, SoundInfo::MAX_CHANNELS);
    }
    for (const auto& stem : info.stems) {
        if (stem.empty() || stem.size() > MAX_NAME_SIZE || stem.contains('\0')) {
            return fmt::format("a stem with the name \"{}\", 1 to {} letters are possible", stem, MAX_NAME_SIZE);
        }
    }
    if (info.frames == 0 || info.frames > MAX_FRAMES) {
        return info.frames == 0 ? "no samples, or an unknown number of them" : fmt::format("{} frames, that cannot be right", info.frames);
    }
    if (info.loop_start >= info.loop_end || info.loop_end > info.frames) {
        return fmt::format("a loop from frame {} to {}, but there are {} frames", info.loop_start, info.loop_end, info.frames);
    }
    return {};
}

class OwnDecoder final : public audio::SoundDecoder {
  public:
    OwnDecoder(ReadFn read, const Header& header) :
        read_(std::move(read)),
        codec_(header.codec),
        data_(dataOffset(header.names_size)) {
        info = {.rate = header.rate, .channels = header.channels, .frames = header.frames, .loop_start = header.loop_start, .loop_end = header.loop_end};
    }

    static audio::OpenedDecoder open(ReadFn read) {
        constexpr u32 MAX_NAMES_SIZE = SoundInfo::MAX_CHANNELS * (MAX_NAME_SIZE + 1);
        Header header;
        if (read(0, {rAs<u8*>(&header), sizeof(header)}) != sizeof(header)) {
            return std::unexpected("ends too early");
        }
        if (header.version != Header::VERSION) {
            return std::unexpected(fmt::format("has version {}, but this engine reads {}. Build it again", header.version, Header::VERSION));
        }
        if (header.codec > SoundCodec::QOA || header.names_size > MAX_NAMES_SIZE) {
            return std::unexpected("is damaged");
        }
        std::string names(header.names_size, '\0');
        if (read(sizeof(header), {rAs<u8*>(names.data()), names.size()}) != names.size()) {
            return std::unexpected("ends too early");
        }
        auto ret = std::make_unique<OwnDecoder>(std::move(read), header);
        for (usize i = 0, end = names.find('\0'); end != std::string::npos; i = end + 1, end = names.find('\0', i)) {
            ret->info.stems.push_back(names.substr(i, end - i));
        }
        return ret;
    }

    usize read(std::span<i16> out) override {
        const usize frames = out.size() / info.channels;
        if (codec_ == SoundCodec::PCM16) {
            const usize frame_size = info.channels * sizeof(i16);
            const usize count = read_(data_ + (at_ * frame_size), {rAs<u8*>(out.data()), out.size_bytes()}) / frame_size;
            at_ += count;
            return count;
        }
        usize done = 0;
        while (done < frames && decodeBlock(at_ / QOA_FRAME_LEN)) {
            const usize skip = at_ % QOA_FRAME_LEN;
            const usize count = std::min(frames - done, QOA_FRAME_LEN - skip);
            std::memcpy(&out[done * info.channels], &block_[skip * info.channels], count * info.channels * sizeof(i16));
            done += count;
            at_ += count;
        }
        return done;
    }

    bool seek(u64 frame) override {
        at_ = frame;
        return true;
    }

  private:
    bool decodeBlock(u64 index) {
        if (index == block_index_) {
            return true;
        }
        block_index_ = UNKNOWN;
        block_.resize(as<usize>(QOA_FRAME_LEN) * info.channels);

        const u32 frames = as<u32>(std::min<u64>(QOA_FRAME_LEN, info.frames - (index * QOA_FRAME_LEN)));
        const u32 size = qoaSize(info.channels, frames);
        packed_.resize(size);
        if (read_(data_ + (index * qoaSize(info.channels, QOA_FRAME_LEN)), packed_) != size) {
            return false;
        }
        // The library believes what is written there, and would read and write as much as it says.
        const u64 expected = as<u64>(info.channels) << 56U | as<u64>(info.rate) << 32U | as<u64>(frames) << 16U | size;
        u64 found = 0;
        std::memcpy(&found, packed_.data(), sizeof(found));
        if (std::byteswap(found) != expected) {
            return false;
        }
        qoa_desc desc{.channels = info.channels, .samplerate = info.rate, .samples = frames, .lms = {}};
        unsigned decoded = 0;
        qoa_decode_frame(packed_.data(), size, &desc, block_.data(), &decoded);
        block_index_ = index;
        return true;
    }

    ReadFn read_;
    SoundCodec codec_;
    u64 data_;
    u64 at_ = 0;
    // The QOA frame that was decoded last.
    u64 block_index_ = UNKNOWN;
    Bytes packed_;
    std::vector<i16> block_;
};
}  // namespace

Expected<ReadFn> openSoundFile(const std::string& name) {
    auto file_r = Files::i().open(name);
    if (!file_r) {
        return std::unexpected(file_r.error());
    }
    return [file = std::move(*file_r)](u64 offset, std::span<u8> out) mutable { return file.read(offset, out).value_or(0); };
}

SoundFile::SoundFile(std::string name, std::unique_ptr<audio::SoundDecoder> decoder) :
    name_(std::move(name)),
    decoder_(std::move(decoder)) {
}

SoundFile::~SoundFile() = default;

const SoundInfo& SoundFile::info() const {
    return decoder_->info;
}

Expected<std::unique_ptr<SoundFile>> SoundFile::open(std::string name, ReadFn read) {
    std::array<u8, 4> start{};
    const usize count = read(0, start);
    const std::string_view magic{rAs<const char*>(start.data()), count};

    audio::OpenedDecoder decoder_r = std::unexpected("is no sound file. Possible are WAV, FLAC, MP3, OGG and the format of the engine");
    if (magic == std::string_view{Header::MAGIC.data(), Header::MAGIC.size()}) {
        decoder_r = OwnDecoder::open(std::move(read));
    } else if (magic == "OggS") {
        decoder_r = audio::openOgg(std::move(read));
    } else if (magic == "RIFF" || magic == "RF64") {
        decoder_r = audio::openWav(std::move(read));
    } else if (magic == "fLaC") {
        decoder_r = audio::openFlac(std::move(read));
    } else if (magic.starts_with("ID3") || (start[0] == 0xFF && (start[1] & 0xE0U) == 0xE0U && (start[1] & 0x06U) != 0)) {
        decoder_r = audio::openMp3(std::move(read));
    }

    if (decoder_r.has_value()) {
        auto& info = (*decoder_r)->info;
        if (info.loop_end == 0) {
            info.loop_end = info.frames;
        }
        if (const auto mistake = findMistake(info); !mistake.empty()) {
            decoder_r = std::unexpected("has " + mistake);
        }
    }
    if (!decoder_r.has_value()) {
        MLE_E("{} {}", name, decoder_r.error());
        return std::unexpected(Result::PARSE_ERROR);
    }
    return std::unique_ptr<SoundFile>{new SoundFile{std::move(name), std::move(*decoder_r)}};
}

Expected<Sound> SoundFile::load(std::string name, ReadFn read) {
    constexpr u64 MAX_SECONDS = 600;
    constexpr u64 PART = 1ULL << 16U;

    const auto file_r = open(std::move(name), std::move(read));
    if (!file_r.has_value()) {
        return std::unexpected(file_r.error());
    }
    auto& file = **file_r;
    Sound ret{.info = file.info(), .samples = {}};
    if (ret.info.frames > MAX_SECONDS * ret.info.rate) {
        MLE_E("{} is {} seconds long. Only {} fit into memory, longer ones can be music", file.name_, ret.info.frames / ret.info.rate, MAX_SECONDS);
        return std::unexpected(Result::UNSUPPORTED);
    }
    // Grows with what is really there, because a damaged file can promise more.
    for (u64 at = 0; at < ret.info.frames; at += PART) {
        const usize size = ret.samples.size();
        ret.samples.resize(size + (std::min(PART, ret.info.frames - at) * ret.info.channels));
        if (const Result res = file.read(at, std::span{ret.samples}.subspan(size)); isError(res)) {
            return std::unexpected(res);
        }
    }
    return ret;
}

Result SoundFile::read(u64 first, std::span<i16> out) {
    const u64 frames = out.size() / info().channels;
    MLE_CHECK(first <= info().frames && frames <= info().frames - first && out.size() % info().channels == 0, "{}: frames {} to {} of {}", name_, first,
              first + frames, info().frames);

    const bool ok = (first == at_ || decoder_->seek(first)) && decoder_->read(out) == frames;
    at_ = ok ? first + frames : UNKNOWN;
    if (!ok && !reported_) {
        reported_ = true;
        MLE_E("{} is damaged or ends too early, near frame {} of {}", name_, first, info().frames);
    }
    return ok ? Result::OK : Result::CORRUPTED;
}

Expected<Bytes> SoundFile::encode(const SoundInfo& info, SoundCodec codec, std::span<const i16> samples) {
    SoundInfo checked = info;
    if (checked.loop_end == 0) {
        checked.loop_end = checked.frames;
    }
    if (const auto mistake = findMistake(checked); !mistake.empty()) {
        MLE_E("Cannot make a sound file with {}", mistake);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }
    MLE_CHECK(samples.size() == info.frames * info.channels, "{} samples for {} frames of {} channels", samples.size(), info.frames, info.channels);

    std::string names;
    for (const auto& stem : info.stems) {
        names += stem;
        names += '\0';
    }
    const Header header{.codec = codec,
                        .channels = as<u8>(info.channels),
                        .rate = info.rate,
                        .names_size = as<u32>(names.size()),
                        .frames = info.frames,
                        .loop_start = checked.loop_start,
                        .loop_end = checked.loop_end};
    Bytes out(dataOffset(names.size()));
    std::memcpy(out.data(), &header, sizeof(header));
    std::ranges::copy(names, out.begin() + sizeof(header));

    if (codec == SoundCodec::PCM16) {
        const auto* bytes = rAs<const u8*>(samples.data());
        out.insert(out.end(), bytes, bytes + samples.size_bytes());
        return out;
    }
    qoa_desc desc{.channels = info.channels, .samplerate = info.rate, .samples = 0, .lms = {}};
    for (auto& lms : desc.lms) {
        lms.weights[2] = -8'192;
        lms.weights[3] = 16'384;
    }
    for (u64 at = 0; at < info.frames; at += QOA_FRAME_LEN) {
        const u32 frames = as<u32>(std::min<u64>(QOA_FRAME_LEN, info.frames - at));
        const usize size = out.size();
        out.resize(size + qoaSize(info.channels, frames));
        qoa_encode_frame(&samples[at * info.channels], &desc, frames, &out[size]);
    }
    return out;
}
}  // namespace mle
