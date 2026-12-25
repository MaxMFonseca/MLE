#include <numeric>
#include <random>

#include "AudioTest.h"

using namespace mle::audio;

namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"  // #embed
// All three are the sound of tones(). FLAC is exact, the others are only close.
constexpr u8 FLAC[] = {
#embed "files/tones.flac"
};
constexpr u8 MP3[] = {
#embed "files/tones.mp3"
};
constexpr u8 OGG[] = {
#embed "files/tones.ogg"
};
#pragma clang diagnostic pop

Bytes bytesOf(std::span<const u8> data) {
    return {data.begin(), data.end()};
}

/// A tenth of a second, another tone on each side.
Sound tones() {
    const auto left = tone(441.0, 22'050, 2'205, 0.4);
    const auto right = tone(1'050.0, 22'050, 2'205, 0.4);
    return makeSound({.rate = 22'050, .channels = 2, .frames = 2'205}, [&](u64 frame, u32 channel) { return (channel == 0 ? left : right).samples[frame]; });
}

/// Something like music: a chord with overtones that fades, and noise like from a drum.
Sound music(u32 channels, u64 frames, f64 chord = 0.2, f64 drum = 0.3) {
    std::minstd_rand random{1};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    std::uniform_real_distribution<f64> noise{-1.0, 1.0};
    return makeSound({.channels = channels, .frames = frames, .loop_start = frames / 7, .loop_end = frames - (frames / 9)}, [&](u64 frame, u32 channel) {
        const f64 time = as<f64>(frame) / 48'000.0;
        const f64 beat = std::fmod(time, 0.25);
        f64 sum = drum * noise(random) * std::exp(-40.0 * beat);
        for (const f64 hz : {220.0, 277.2, 329.6 + (channel * 55.0)}) {
            for (int overtone = 1; overtone <= 8; ++overtone) {
                sum += chord / (overtone * overtone) * std::sin(2.0 * std::numbers::pi * hz * overtone * time) * std::exp(-3.0 * beat * overtone);
            }
        }
        return as<i16>(20'000.0 * sum);
    });
}

/// How much louder the sound is than the difference between both.
f64 distanceDb(std::span<const i16> a, std::span<const i16> b) {
    f64 power = 1.0;
    f64 error = 1.0;
    for (usize i = 0; i < a.size(); ++i) {
        const f64 difference = as<f64>(a[i]) - b[i];
        power += as<f64>(a[i]) * a[i];
        error += difference * difference;
    }
    return 10.0 * std::log10(power / error);
}

/// `format` is 1 for whole numbers and 3 for f32.
Bytes makeWav(const Sound& sound, u32 bytes_per_sample, u16 format = 1) {
    const u32 frame_size = sound.info.channels * bytes_per_sample;
    const u32 data_size = as<u32>(sound.info.frames) * frame_size;
    Bytes out;
    const auto text = [&](std::string_view letters) { out.insert(out.end(), letters.begin(), letters.end()); };
    const auto number = [&](u32 value, u32 bytes) {
        for (u32 i = 0; i < bytes; ++i) {
            out.push_back(as<u8>(value >> (8 * i)));
        }
    };
    text("RIFF");
    number(36 + data_size, 4);
    text("WAVEfmt ");
    number(16, 4);
    number(format, 2);
    number(sound.info.channels, 2);
    number(sound.info.rate, 4);
    number(sound.info.rate * frame_size, 4);
    number(frame_size, 2);
    number(8 * bytes_per_sample, 2);
    text("data");
    number(data_size, 4);
    for (const i16 sample : sound.samples) {
        if (format == 3) {
            number(std::bit_cast<u32>(as<f32>(sample) / 32'768.0F), 4);
        } else if (bytes_per_sample == 1) {
            number(as<u32>((sample + 32'768) / 256), 1);
        } else {
            number(as<u32>(sample) << (8 * (bytes_per_sample - 2)), bytes_per_sample);
        }
    }
    return out;
}

/// An OGG file that somebody has changed on purpose: every page has the right checksum again.
Bytes changedOgg(usize at, auto value) {
    auto file = bytesOf(OGG);
    std::memcpy(&file[at], &value, sizeof(value));
    for (usize page = 0; page < file.size();) {
        const std::span segments{&file[page + 27], file[page + 26]};
        const usize size = std::accumulate(segments.begin(), segments.end(), 27 + segments.size());
        u32 crc = 0;
        std::memcpy(&file[page + 22], &crc, sizeof(crc));
        for (const u8 byte : std::span{file}.subspan(page, size)) {
            crc ^= as<u32>(byte) << 24U;
            for (int bit = 0; bit < 8; ++bit) {
                crc = (crc << 1U) ^ ((crc >> 31U) * 0x04c11db7U);
            }
        }
        std::memcpy(&file[page + 22], &crc, sizeof(crc));
        page += size;
    }
    return file;
}

std::map<std::string, Bytes> everyFormat() {
    const auto sound = tones();
    return {{"pcm", unwrap(SoundFile::encode(sound.info, SoundCodec::PCM16, sound.samples))},
            {"qoa", unwrap(SoundFile::encode(sound.info, SoundCodec::QOA, sound.samples))},
            {"wav", makeWav(sound, 2)},
            {"flac", bytesOf(FLAC)},
            {"mp3", bytesOf(MP3)},
            {"ogg", bytesOf(OGG)}};
}

Expected<Sound> load(MemoryFiles& files, const std::string& name, const Bytes& bytes) {
    return SoundFile::load(name, files.read(bytes));
}
}  // namespace

TEST(SoundFile, KeepsPcmExactly) {
    auto sound = music(4, 10'000);
    sound.info.rate = 44'100;
    sound.info.stems = {"calm", "Kämpfen"};
    MemoryFiles files;
    const auto bytes = unwrap(SoundFile::encode(sound.info, SoundCodec::PCM16, sound.samples));
    const auto copy = unwrap(load(files, "a", bytes));
    EXPECT_EQ(copy.samples, sound.samples);
    EXPECT_EQ(copy.info.rate, 44'100U);
    EXPECT_EQ(copy.info.channels, 4U);
    EXPECT_EQ(copy.info.frames, 10'000U);
    EXPECT_EQ(copy.info.loop_start, sound.info.loop_start);
    EXPECT_EQ(copy.info.loop_end, sound.info.loop_end);
    EXPECT_EQ(copy.info.stems, sound.info.stems);
}

TEST(SoundFile, AnotherFormatNeedsAnotherVersion) {
    const std::array<i16, 3> samples{1, 2, -1};
    const auto bytes = unwrap(SoundFile::encode({.frames = 3, .loop_start = 1, .stems = {"a"}}, SoundCodec::PCM16, samples));
    const Bytes expected{'M', 'L', 'E', 'A', 1,    0,   0, 1, 0x80, 0xBB, 0, 0, 2, 0, 0, 0,  // Version, codec, channels, rate, size of the names
                         3,   0,   0,   0,   0,    0,   0, 0, 1,    0,    0, 0, 0, 0, 0, 0,  // Frames, start of the loop
                         3,   0,   0,   0,   0,    0,   0, 0, 'a',  0,    0, 0, 0, 0, 0, 0,  // End of the loop, names
                         1,   0,   2,   0,   0xFF, 0xFF};
    EXPECT_EQ(bytes, expected) << "the engine would misread all files that exist already";
}

TEST(SoundFile, QoaIsAFifthOfTheSizeAndCloseToTheOriginal) {
    struct Case {
        f64 chord;
        f64 drum;
        f64 min_distance_db;
    };
    MemoryFiles files;
    for (const auto& [chord, drum, min_distance_db] : {Case{0.2, 0.0, 50.0}, {0.2, 0.3, 25.0}, {0.0, 0.3, 15.0}}) {
        const auto sound = music(1, 48'000, chord, drum);
        const auto pcm = unwrap(SoundFile::encode(sound.info, SoundCodec::PCM16, sound.samples));
        const auto qoa = unwrap(SoundFile::encode(sound.info, SoundCodec::QOA, sound.samples));
        EXPECT_NEAR(as<f64>(qoa.size()) / as<f64>(pcm.size()), 0.2, 0.01);
        const auto copy = unwrap(load(files, "a", qoa));
        ASSERT_EQ(copy.samples.size(), sound.samples.size());
        EXPECT_GT(distanceDb(sound.samples, copy.samples), min_distance_db) << chord << " " << drum;
        EXPECT_EQ(copy.info.loop_end, sound.info.loop_end);
    }
}

TEST(SoundFile, ReadsTheUsualFormats) {
    MemoryFiles files;
    auto all = everyFormat();
    all["wav, 8 bits"] = makeWav(tones(), 1);
    all["wav, 24 bits"] = makeWav(tones(), 3);
    all["wav, 32 bits"] = makeWav(tones(), 4);
    all["wav, f32"] = makeWav(tones(), 4, 3);
    all["mp3, no tag"] = bytesOf(std::span{MP3}.subspan(37));  // "ID3" is only the start of a tag.
    for (const auto& [name, bytes] : all) {
        const auto sound_r = load(files, name, bytes);
        ASSERT_TRUE(sound_r.has_value()) << name;
        const auto& [info, samples] = *sound_r;
        EXPECT_EQ(info.rate, 22'050U) << name;
        ASSERT_EQ(info.channels, 2U) << name;
        EXPECT_EQ(info.frames, 2'205U) << name;
        EXPECT_EQ(info.loop_start, 0U) << name;
        EXPECT_EQ(info.loop_end, 2'205U) << name;
        const f64 distance = distanceDb(tones().samples, samples);
        EXPECT_GT(distance, name.starts_with("mp3") || name == "ogg" || name == "wav, 8 bits" ? 15.0 : 40.0) << name;
    }
}

TEST(SoundFile, AWavBringsTheLoopOfItsEditor) {
    MemoryFiles files;
    const auto good = makeWav(tones(), 2);
    struct Case {
        u32 last;
        u64 loop_start;
        u64 loop_end;
    };
    for (const auto& [last, loop_start, loop_end] : {Case{1'999, 500, 2'000}, {2'204, 500, 2'205}, {2'205, 0, 2'205}, {499, 0, 2'205}}) {
        const std::array<u32, 17> loop{0x6C70'6D73, 60, 0, 0, 0, 60, 0, 0, 0, 1, 0, 0, 0, 500, last, 0, 0};
        auto bytes = good;
        bytes.insert(bytes.end(), rAs<const u8*>(loop.data()), rAs<const u8*>(loop.data()) + sizeof(loop));
        const auto sound = unwrap(load(files, "loop", bytes));
        EXPECT_EQ(sound.info.frames, 2'205U);
        EXPECT_EQ(sound.info.loop_start, loop_start) << last;
        EXPECT_EQ(sound.info.loop_end, loop_end) << last;
    }
}

TEST(SoundFile, AnyPartIsTheSameAsInTheWhole) {
    const auto sound = music(2, 40'000);
    MemoryFiles files;
    auto all = everyFormat();
    all["long pcm"] = unwrap(SoundFile::encode(sound.info, SoundCodec::PCM16, sound.samples));
    all["long qoa"] = unwrap(SoundFile::encode(sound.info, SoundCodec::QOA, sound.samples));
    std::minstd_rand random{1};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    for (const auto& [name, bytes] : all) {
        const auto whole = unwrap(load(files, name, bytes));
        const auto file = unwrap(SoundFile::open(name, files.read(bytes)));
        u64 next = 0;
        for (int i = 0; i < 50; ++i) {
            // Every third one goes on where the last one ended.
            const u64 first = i % 3 == 0 ? next : random() % whole.info.frames;
            const u64 count = std::min<u64>(random() % 3'000, whole.info.frames - first);
            std::vector<i16> part(count * 2);
            ASSERT_EQ(file->read(first, part), Result::OK) << name;
            ASSERT_TRUE(std::ranges::equal(part, std::span{whole.samples}.subspan(first * 2, count * 2))) << name << " from " << first;
            next = (first + count) % whole.info.frames;
        }
    }
}

TEST(SoundFile, RefusesWhatIsNoSound) {
    MemoryFiles files;
    const auto text = std::string_view{"RIFF is not enough to be a sound, there has to be more in it than these words."};
    for (const auto& bytes : {Bytes{}, Bytes{1}, Bytes(1'000, 0), Bytes(1'000, 0xFF), Bytes{text.begin(), text.end()}, Bytes{'M', 'L', 'E', 'A'}}) {
        EXPECT_FALSE(SoundFile::open("nonsense", files.read(bytes)).has_value());
    }
    EXPECT_FALSE(SoundFile::open("broken disk", [](u64, std::span<u8>) { return 0UZ; }).has_value());
}

TEST(SoundFile, RefusesImpossibleNumbers) {
    MemoryFiles files;
    const auto sound = tones();
    const auto good = unwrap(SoundFile::encode(sound.info, SoundCodec::QOA, sound.samples));
    ASSERT_TRUE(load(files, "good", good).has_value());
    // Where a number is in the header, its size, and what it should not be.
    struct Change {
        usize at;
        usize size;
        u64 value;
    };
    for (const auto& [at, size, value] : {Change{4, 1, 2},
                                          {5, 1, 7},
                                          {6, 1, 0},
                                          {6, 1, 3},
                                          {6, 1, 255},
                                          {8, 4, 0},
                                          {8, 4, 0xFFFF'FFFF},
                                          {12, 4, 0xFFFF'FFFF},
                                          {16, 8, 0},
                                          {16, 8, ~0ULL},
                                          {24, 8, 2'205},
                                          {24, 8, ~0ULL},
                                          {32, 8, 2'206}}) {
        auto bad = good;
        std::memcpy(&bad[at], &value, size);
        EXPECT_FALSE(load(files, "bad", bad).has_value()) << value << " at " << at;
    }
}

TEST(SoundFile, WritesOnlyWhatItCanRead) {
    const std::vector<i16> samples(9'000);
    for (const auto& info :
         {SoundInfo{.rate = 0, .channels = 1, .frames = 9'000}, SoundInfo{.channels = 3, .frames = 3'000}, SoundInfo{.channels = 9, .frames = 1'000},
          SoundInfo{.channels = 1, .frames = 9'000, .loop_start = 9'000}, SoundInfo{.channels = 1, .frames = 9'000, .loop_end = 9'001},
          SoundInfo{.channels = 1, .frames = 9'000, .stems = {"a", "b"}}, SoundInfo{.channels = 2, .frames = 4'500, .stems = {"a", ""}}}) {
        EXPECT_EQ(SoundFile::encode(info, SoundCodec::PCM16, samples).error_or(Result::OK), Result::INVALID_ARGUMENT);
    }
}

TEST(SoundFile, LoadsNoMusicThatIsTooLong) {
    // A header that promises an hour. There is no need to read it to refuse it.
    auto bytes = unwrap(SoundFile::encode({.frames = 10}, SoundCodec::PCM16, std::vector<i16>(10)));
    const u64 frames = 3'600ULL * 48'000;
    std::memcpy(&bytes[16], &frames, 8);
    std::memcpy(&bytes[32], &frames, 8);
    MemoryFiles files;
    EXPECT_EQ(load(files, "hour", bytes).error_or(Result::OK), Result::UNSUPPORTED);
    EXPECT_TRUE(SoundFile::open("hour", files.read(bytes)).has_value()) << "but it can be played";
}

TEST(SoundFile, OneDamagedPartDoesNotSpoilTheRest) {
    const TempDir dir;
    const ServiceScope<Logger> logger{dir.path()};
    constexpr usize HEADER = 48;
    constexpr usize BLOCK_SIZE = 8 + (2 * 16) + (2 * 256 * 8);  // QOA has 5120 frames in it.
    const auto sound = music(2, 20'000);
    MemoryFiles files;
    auto bytes = unwrap(SoundFile::encode(sound.info, SoundCodec::QOA, sound.samples));
    bytes[HEADER + BLOCK_SIZE] = 8;  // Channels
    const auto file = unwrap(SoundFile::open("scratched", files.read(bytes)));
    std::vector<i16> part(2'000);
    EXPECT_EQ(file->read(4'000, part), Result::OK);
    EXPECT_EQ(file->read(5'120, part), Result::CORRUPTED);
    EXPECT_EQ(file->read(6'120, part), Result::CORRUPTED);
    EXPECT_EQ(file->read(10'240, part), Result::OK);
    const auto lines = Logger::i().recentLines(10);
    EXPECT_EQ(std::ranges::count_if(lines, [](const auto& line) { return line.contains("scratched is damaged"); }), 1) << "one message is enough";
}

TEST(SoundFile, NoticesEveryChangeOfAnOggFile) {
    const Quiet quiet;
    MemoryFiles files;
    for (usize at = 0; at < std::size(OGG); at += 17) {
        auto bad = bytesOf(OGG);
        ++bad[at];
        EXPECT_FALSE(SoundFile::open("changed", files.read(bad)).has_value()) << at;
    }
}

TEST(SoundFile, AnOggFileMayLie) {
    MemoryFiles files;
    // stb_vorbis would make room for two billion comments.
    EXPECT_TRUE(load(files, "comments", changedOgg(117, 0x7FFF'FFFFU)).has_value());

    // The last page says that it ends after ten seconds.
    const auto bytes = changedOgg(3'651, u64{220'500});
    const auto file = unwrap(SoundFile::open("length", files.read(bytes)));
    EXPECT_EQ(file->info().frames, 220'500U);
    std::vector<i16> part(2'000);
    EXPECT_EQ(file->read(100'000, part), Result::CORRUPTED);
    EXPECT_EQ(file->read(1'000, part), Result::OK);
}

TEST(SoundFile, DamagedFilesAreAnErrorOrNoise) {
    const Quiet quiet;
    MemoryFiles files;
    std::minstd_rand random{1};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    for (const auto& [name, good] : everyFormat()) {
        for (int i = 0; i < 100; ++i) {
            auto bad = good;
            if (i % 4 == 0) {
                bad.resize(random() % good.size());
            }
            const usize area = i % 2 == 0 ? std::min<usize>(100, bad.size()) : bad.size();  // Headers are the interesting part.
            for (u32 change = random() % 8; change > 0 && area > 0; --change) {
                bad[random() % area] = as<u8>(random());
            }
            const auto file_r = SoundFile::open(name, files.read(bad));
            if (!file_r.has_value()) {
                continue;
            }
            const auto& info = (*file_r)->info();
            ASSERT_GT(info.frames, 0U);
            ASSERT_LE(info.channels, SoundInfo::MAX_CHANNELS);
            std::vector<i16> part(std::min<u64>(info.frames, 5'000) * info.channels);
            for (const u64 first : {u64{0}, info.frames - (part.size() / info.channels), u64{0}}) {
                const Result res = (*file_r)->read(first, part);
                ASSERT_TRUE(res == Result::OK || res == Result::CORRUPTED);
            }
        }
    }
}
