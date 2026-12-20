#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>

#include "SoundDecoder.h"

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_STDIO
#include <stb_vorbis.c>  // NOLINT(bugprone-suspicious-include)

namespace mle::audio {
namespace {
constexpr auto OGG_CRC = [] {
    std::array<u32, 256> table{};
    for (u32 i = 0; i < table.size(); ++i) {
        u32 crc = i << 24U;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc << 1U) ^ ((crc >> 31U) * 0x04c11db7U);
        }
        table[i] = crc;
    }
    return table;
}();

/// A page of an OGG file starts with this. The last byte says how many segments it has, and their sizes come next.
constexpr usize HEADER_SIZE = 27;

/// Returns the size of the page at the start of `file`, or 0 when it is damaged.
usize checkPage(std::span<const u8> file) {
    constexpr usize CRC_AT = 22;
    if (file.size() < HEADER_SIZE || std::memcmp(file.data(), "OggS", 4) != 0 || file.size() < HEADER_SIZE + file[HEADER_SIZE - 1]) {
        return 0;
    }
    usize size = HEADER_SIZE + file[HEADER_SIZE - 1];
    for (const u8 segment : file.subspan(HEADER_SIZE, file[HEADER_SIZE - 1])) {
        size += segment;
    }
    if (file.size() < size) {
        return 0;
    }
    u32 expected = 0;
    std::memcpy(&expected, &file[CRC_AT], sizeof(expected));
    u32 crc = 0;
    for (usize i = 0; i < size; ++i) {
        const u8 byte = i >= CRC_AT && i < CRC_AT + sizeof(expected) ? 0 : file[i];
        crc = (crc << 8U) ^ OGG_CRC[(crc >> 24U) ^ byte];
    }
    return crc == expected ? size : 0;
}

/// The second page starts with a text and a list of comments. Nobody needs them, but stb_vorbis would reserve memory for every size in there.
/// So both become empty. Returns false when there are no comments, which every Vorbis file has.
bool clearComments(std::span<u8> page) {
    constexpr std::string_view TYPE = "\x03vorbis";
    constexpr std::array<u8, 9> EMPTY{0, 0, 0, 0, 0, 0, 0, 0, 1};  // Size of the text, number of comments, end.
    if (page.size() <= HEADER_SIZE || page[HEADER_SIZE - 1] == 0 || page[HEADER_SIZE] < TYPE.size() + EMPTY.size()) {
        return false;
    }
    const auto packet = page.subspan(HEADER_SIZE + page[HEADER_SIZE - 1]);
    if (std::memcmp(packet.data(), TYPE.data(), TYPE.size()) != 0) {
        return false;
    }
    std::ranges::copy(EMPTY, packet.begin() + TYPE.size());
    return true;
}

/// All of the file is in memory, because stb_vorbis cannot read it with a function.
class VorbisDecoder final : public SoundDecoder {
  public:
    static OpenedDecoder open(ReadFn read) {
        constexpr usize PART = 1UZ << 20U;
        constexpr usize MAX_SIZE = 256 * PART;
        auto ret = std::make_unique<VorbisDecoder>();
        auto& file = ret->file_;
        usize size = 0;
        for (usize count = PART; count == PART; size += count) {
            if (size >= MAX_SIZE) {
                return std::unexpected("is too large, OGG files can have up to 256 MB");
            }
            file.resize(size + PART);
            count = read(size, std::span{file}.subspan(size));
        }
        file.resize(size);

        // stb_vorbis believes what it reads and does not compare the checksums, so nothing damaged may get there.
        std::span<u8> second_page;
        for (usize at = 0; at < size;) {
            const usize page = checkPage(std::span{file}.subspan(at));
            if (page == 0) {
                return std::unexpected(fmt::format("is damaged at byte {} of {}", at, size));
            }
            at += page;
            if (second_page.empty()) {
                second_page = std::span{file}.subspan(at);
            }
        }
        if (!clearComments(second_page)) {
            return std::unexpected("is an OGG file without Vorbis sound");
        }

        int error = 0;
        ret->vorbis_.reset(stb_vorbis_open_memory(file.data(), as<int>(size), &error, nullptr));
        if (!ret->vorbis_) {
            return std::unexpected(fmt::format("cannot be decoded, stb_vorbis gives error {}", error));
        }
        const auto vorbis = stb_vorbis_get_info(ret->vorbis_.get());
        ret->info.rate = vorbis.sample_rate;
        ret->info.channels = as<u32>(vorbis.channels);
        ret->info.frames = stb_vorbis_stream_length_in_samples(ret->vorbis_.get());
        return ret;
    }

    usize read(std::span<i16> out) override {
        const int count = stb_vorbis_get_samples_short_interleaved(vorbis_.get(), as<int>(info.channels), out.data(), as<int>(out.size()));
        return as<usize>(count);
    }
    /// Decodes everything before it. stb_vorbis_seek() believes the pages when they say where they are, and reads other memory when that is wrong.
    bool seek(u64 frame) override {
        std::array<i16, 4'096> skipped{};
        bool ok = stb_vorbis_seek_start(vorbis_.get()) != 0;
        for (u64 at = 0; at < frame && ok;) {
            const usize count = read(std::span{skipped}.first(std::min<u64>(frame - at, skipped.size() / info.channels) * info.channels));
            at += count;
            ok = count > 0;
        }
        return ok;
    }

  private:
    struct Closer {
        void operator()(stb_vorbis* v) const { stb_vorbis_close(v); }
    };

    Bytes file_;
    std::unique_ptr<stb_vorbis, Closer> vorbis_;
};
}  // namespace

OpenedDecoder openOgg(ReadFn read) {
    return VorbisDecoder::open(std::move(read));
}
}  // namespace mle::audio
