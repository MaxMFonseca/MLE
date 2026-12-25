#pragma once

#include <fstream>
#include <optional>

#include "../lua/LuaTest.h"
#include "AudioTest.h"
#include "mle/audio/Audio.h"
#include "mle/core/Console.h"

/// Audio as a game has it, but without a sound card. The tables and the sound files are in an empty folder.
class GameAudio : public LuaTest {
  protected:
    static constexpr usize UPDATE = 800;  ///< Frames that are heard between two updates
    static constexpr f32 DT = 1.0F / 60.0F;

    std::optional<ServiceScope<Audio>> audio_;

    void SetUp() override {
        LuaTest::SetUp();
        Console::i().reset();
        audio_.emplace(Audio::CI{.device = false});
    }
    void TearDown() override {
        audio_.reset();
        Console::i().reset();
    }

    void writeSound(const std::string& name, const Sound& sound) const {
        const auto path = dir_ / "game" / name;
        std::filesystem::create_directories(path.parent_path());
        const auto bytes = unwrap(SoundFile::encode(sound.info, SoundCodec::PCM16, sound.samples));
        // Not writeFileAtomic(): on Windows, nobody can replace a file that the music reads, but everybody can write into it.
        std::ofstream file{path, std::ios::binary};
        file.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
        ASSERT_TRUE(file.good());
    }

    /// Writes one of the tables, like audio/events.lua. Audio reads it with begin() or reload().
    void writeTable(const std::string& name, std::string_view entries) { write("audio/" + name, fmt::format("return {{ {} }}", entries)); }
    void begin() {
        Audio::i().setLua(&lua_);
        EXPECT_TRUE(lua_.errors().empty()) << lua_.errors().front();
        Audio::i().update(DT);
    }
    /// What the client does after files have changed. Each of them has to be new for a watcher.
    void reload(const std::vector<std::string>& files) {
        time_ += 1s;
        for (const auto& file : files) {
            std::filesystem::last_write_time(dir_ / "game" / file, std::filesystem::file_time_type::clock::now() + time_);
        }
        std::vector<std::string> changed;
        for (int i = 0; i < 3; ++i) {
            Files::i().watch_->next = {};
            std::ranges::copy(Files::i().takeChanged(), std::back_inserter(changed));
        }
        EXPECT_TRUE(std::ranges::is_permutation(changed, files)) << fmt::format("{}", fmt::join(changed, ", "));
        std::ranges::copy(lua_.reload(changed), std::back_inserter(changed));
        Audio::i().reload(changed);
        Audio::i().update(DT);
    }

    /// What is heard during the next updates.
    static audio::Output run(usize updates) {
        audio::Output out;
        std::vector<f32> part(2 * UPDATE);
        for (usize i = 0; i < updates; ++i) {
            Audio::i().update(DT);
            Audio::i().render(part);
            for (usize j = 0; j < part.size(); j += 2) {
                out.left.push_back(part[j]);
                out.right.push_back(part[j + 1]);
            }
        }
        return out;
    }
    /// Left and right after a moment, when nothing changes any more.
    static vec2f level(usize updates = 20) {
        const auto out = run(updates);
        return {out.left.back(), out.right.back()};
    }

    /// How loud each sound of an event is on the left. The oldest is the first, and those that cannot be heard are left out.
    static std::vector<f32> gains(std::string_view event) {
        std::vector<f32> ret;
        for (const auto& voice : Audio::i().voices()) {
            if (voice.event == event && voice.heard) {
                ret.push_back(std::round(voice.gain.x * 1'000.0F) / 1'000.0F);
            }
        }
        return ret;
    }
    static u32 count(std::string_view event, PlayResult result) {
        for (const auto& [name, counts] : Audio::i().counts()) {
            if (name == event) {
                return counts[as<usize>(result)];
            }
        }
        return 0;
    }

  private:
    std::chrono::seconds time_{};
};
