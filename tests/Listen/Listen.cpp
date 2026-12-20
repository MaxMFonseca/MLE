// What does QOA take away from music? Only ears can tell:
//
// Listen song.flac
//
// It writes song.pcm.wav and song.qoa.wav next to it, for any player. Then it plays both at the same time, and Enter changes which one is heard.

#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "mle/audio/Device.h"
#include "mle/audio/Mixer.h"
#include "mle/audio/Streams.h"
#include "mle/core/Assert.h"
#include "mle/core/Threads.h"
#include "mle/utils/File.h"

using namespace mle;
using namespace std::chrono_literals;

namespace {
ReadFn reader(const Bytes& bytes) {
    return [&bytes](u64 offset, std::span<u8> out) {
        const usize begin = std::min<usize>(offset, bytes.size());
        const usize count = std::min(out.size(), bytes.size() - begin);
        std::copy_n(bytes.begin() + as<std::ptrdiff_t>(begin), count, out.begin());
        return count;
    };
}

Bytes makeWav(const Sound& sound) {
    const u32 frame_size = 2 * sound.info.channels;
    const u32 size = as<u32>(sound.samples.size()) * 2;
    Bytes out;
    const auto text = [&](std::string_view letters) { out.insert(out.end(), letters.begin(), letters.end()); };
    const auto number = [&](u32 value, u32 bytes) {
        for (u32 i = 0; i < bytes; ++i) {
            out.push_back(as<u8>(value >> (8 * i)));
        }
    };
    text("RIFF");
    number(36 + size, 4);
    text("WAVEfmt ");
    number(16, 4);
    number(1, 2);
    number(sound.info.channels, 2);
    number(sound.info.rate, 4);
    number(sound.info.rate * frame_size, 4);
    number(frame_size, 2);
    number(16, 2);
    text("data");
    number(size, 4);
    for (const i16 sample : sound.samples) {
        number(as<u16>(sample), 2);
    }
    return out;
}

/// Plays both files as stems of the same music until there is no more input.
void play(const std::map<std::string, Bytes>& files) {
    audio::Streams streams{[&files](const std::string& name) { return Expected<ReadFn>{reader(files.at(name))}; }};
    audio::Mixer mixer;
    const auto voice = mixer.start({.stream = streams.open({.files = {"PCM", "QOA"}, .loop = true}), .stems = {1.0F, 0.0F}});
    mixer.update();
    const std::jthread thread{[&](const std::stop_token& stop) {
        threads::setCurrent(ThreadRole::AUDIO, "Audio");
        audio::Device device{mixer};
        while (!stop.stop_requested()) {
            device.update(audio::Device::Clock::now());
            if (!streams.fill()) {
                streams.wait(20ms);
            }
        }
    }};

    bool qoa = false;
    std::cout << "Enter changes between PCM and QOA, q and Enter ends.\nThis is PCM\n";
    for (std::string line; std::getline(std::cin, line) && line != "q";) {
        qoa = !qoa;
        mixer.setStems(voice, std::array{qoa ? 0.0F : 1.0F, qoa ? 1.0F : 0.0F}, 10.0F);
        mixer.update();
        std::cout << "This is " << (qoa ? "QOA" : "PCM") << "\n";
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cout << "Listen <a WAV, FLAC, MP3 or OGG file>\n";
        return 1;
    }
    const std::string name = argv[1];
    const auto bytes_r = readFileBytes(name);
    if (!bytes_r) {
        std::cout << "Cannot read " << name << "\n";
        return 1;
    }
    const auto original_r = SoundFile::load(name, reader(*bytes_r));
    if (!original_r) {
        return 1;  // The log says why.
    }
    const auto& [info, samples] = *original_r;
    const std::map<std::string, Bytes> files{
        {"PCM", unwrap(SoundFile::encode(info, SoundCodec::PCM16, samples))},
        {"QOA", unwrap(SoundFile::encode(info, SoundCodec::QOA, samples))},
    };
    for (const auto& [codec, ending] : {std::pair{"PCM", ".pcm.wav"}, {"QOA", ".qoa.wav"}}) {
        const auto path = Path{name}.replace_extension(ending);
        const auto& bytes = files.at(codec);
        if (isError(writeFileAtomic(path, makeWav(unwrap(SoundFile::load(codec, reader(bytes))))))) {
            return 1;
        }
        std::cout << fmt::format("{}: {} KB in the game, for your player {}\n", codec, bytes.size() / 1'024, path.string());
    }
    play(files);
    return 0;
}
