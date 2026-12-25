#include <chrono>
#include <cstdlib>
#include <fstream>
#include <ranges>
#include <thread>

#include "Glb.h"
#include "World.h"
#include "Zip.h"
#include "mle/cook/Build.h"
#include "mle/core/Jobs.h"
#include "mle/core/Logger.h"
// Needs Logger.h first.
#include <spdlog/sinks/base_sink.h>

namespace {
using cook::BuildResult;
using cook::Quality;
using Contents = std::map<std::string, Bytes>;

/// A picture with one color. All of them have the same size as a file, whatever the color is.
Bytes picture(vec4u8 color, u32 side = 8) {
    return png({side, side}, std::vector<vec4u8>(usize{side} * side, color));
}
constexpr vec4u8 RED{200, 0, 0, 255};
constexpr vec4u8 BLUE{0, 0, 200, 255};

BuildResult build(const Path& from, const Path& to, Quality quality = Quality::FAST, i32 workers = 3) {
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = workers}};
    return cook::buildFolder({.from = from, .to = to, .quality = quality});
}

/// Everything in a folder but what belongs to the cooker itself
Contents contentsOf(const Path& folder) {
    Contents ret;
    for (const auto& path : getEntriesInDirectory(folder, true).value_or(std::vector<Path>{})) {
        if (const auto name = toText(path.lexically_relative(folder)); !name.starts_with('.')) {
            ret[name] = std::filesystem::is_directory(path) ? Bytes{} : readFileBytes(path).value_or(Bytes{});
        }
    }
    return ret;
}

/// Some sources in a folder, and the folder with what was cooked of them
struct Game {
    TempDir dir;
    Path from = dir / "res";
    Path to = dir / "cooked";
    std::filesystem::file_time_type time = std::filesystem::file_time_type::clock::now() - std::chrono::hours{1};

    Game() {
        write("red.png", picture(RED));
        write("ui/blue.png", picture(BLUE));
        write("ui/icons/red.png", picture(RED));
        const auto glb = orc();
        write("enemies/orc.glb", glb.bytes());
        write("enemies/wolf.gltf", glb.json("wolf.bin"));
        write("enemies/wolf.bin", glb.bin);
        write("enemies/wolf.lua", "This is no file for the cooker");
    }

    /// Every file is an hour old, and newer than the one before.
    void write(const std::string& name, const auto& content) {
        std::filesystem::create_directories((from / name).parent_path());
        std::ofstream{from / name, std::ios::binary}.write(rAs<const char*>(content.data()), as<std::streamsize>(content.size()));
        time += 1s;
        std::filesystem::last_write_time(from / name, time);
    }
    void write(const std::string& name, const char* text) { write(name, std::string{text}); }

    /// Cooks, and compares everything with what a new folder would get.
    [[nodiscard]] BuildResult cook(Quality quality = Quality::FAST) const {
        auto ret = build(from, to, quality);
        std::filesystem::remove_all(dir / "clean");
        EXPECT_EQ(build(from, dir / "clean", quality, 0).errors, ret.errors);
        EXPECT_EQ(contentsOf(to), contentsOf(dir / "clean"));
        return ret;
    }
};

/// Ends the program when something is written to the log for the third time, and that is when the third file is ready.
class ExitSink final : public spdlog::sinks::base_sink<std::mutex> {
    void sink_it_(const spdlog::details::log_msg& /*msg*/) override {
        if (++count_ == 3) {
            std::_Exit(3);
        }
    }
    void flush_() override {}
    int count_ = 0;
};
}  // namespace

TEST(CookBuild, CooksOnlyWhatHasChanged) {
    Game game;
    game.write("cook.lua", R"(return { { match = "ui/**.png", max_texture = 8 }, { match = "enemies/*", lods = 4 } })");
    EXPECT_EQ(game.cook().cooked, 5U);
    EXPECT_EQ(game.cook().cooked, 0U);
    const auto cooked = contentsOf(game.to);

    game.write("red.png", picture(RED));
    EXPECT_EQ(game.cook().cooked, 0U) << "Only its time is new.";
    game.write("red.png", picture(BLUE));
    EXPECT_EQ(game.cook().cooked, 1U);

    game.write("cook.lua", R"(return { { match = "ui/**.png", max_texture = 4 }, { match = "enemies/*", lods = 4 } })");
    EXPECT_EQ(game.cook().cooked, 2U) << "The two in ui/";
    game.write("cook.lua", R"(return { { match = "enemies/*", lods = 4 }, { match = "ui/*", max_texture = 4 }, { match = "ui/icons/*", max_texture = 4 } })");
    EXPECT_EQ(game.cook().cooked, 0U) << "It says the same in another way.";

    game.write("enemies/orc.glb.lua", "return { lods = 1 }");
    EXPECT_EQ(game.cook().cooked, 1U);
    auto bin = orc().bin;
    bin.back() = as<char>(bin.back() + 1);
    game.write("enemies/wolf.bin", bin);
    EXPECT_EQ(game.cook().cooked, 1U) << "enemies/wolf.gltf needs it.";
}

TEST(CookBuild, CookedFilesGoWithTheirSources) {
    const Game game;
    EXPECT_EQ(game.cook().removed, 0U);
    std::filesystem::remove_all(game.from / "ui");
    std::filesystem::remove(game.from / "enemies/orc.glb");
    EXPECT_EQ(game.cook().removed, 3U);
    EXPECT_FALSE(std::filesystem::exists(game.to / "ui")) << "Nothing is left in this folder.";

    // Somebody has given the wrong folder.
    std::ofstream{game.to / "enemies/diary.txt"} << "mine";
    std::filesystem::remove_all(game.from / "enemies");
    EXPECT_EQ(build(game.from, game.to).removed, 3U) << "The wolf and its two pictures";
    EXPECT_FALSE(std::filesystem::exists(game.to / "shared"));
    EXPECT_TRUE(std::filesystem::exists(game.to / "enemies/diary.txt"));
}

/// The orc and the wolf have the same picture, once as a color and once as a normal map.
TEST(CookBuild, ModelsShareTheirPictures) {
    Game game;
    const auto shared = [&] {
        std::map<std::string, Bytes> ret;
        for (auto& [name, bytes] : contentsOf(game.to)) {
            if (name.starts_with("shared/")) {
                ret[name] = std::move(bytes);
            }
        }
        return ret;
    };
    ASSERT_EQ(game.cook().cooked, 5U);
    ASSERT_EQ(shared().size(), 2U);
    const Cooked whole{orc()};
    for (const auto* const name : {"enemies/orc.glb.cooked", "enemies/wolf.gltf.cooked"}) {
        const auto bytes = contentsOf(game.to).at(name);
        const auto file = cook::File::open(bytes).value_or(cook::File{});
        for (const auto* const role : {"baseColor", "normal"}) {
            const auto* const part = file.find(role, cook::Kind::TEXTURE);
            ASSERT_NE(part, nullptr);
            EXPECT_TRUE(part->isShared());
            EXPECT_TRUE(file.data(*part).empty());
            const auto picture = shared().at(part->sharedName() + ".cooked");
            EXPECT_TRUE(file.isIntact(*part, picture));
            EXPECT_TRUE(std::ranges::equal(picture, whole.file.data(*whole.part<cook::TextureInfo>(role)))) << "The same as in a file that has everything";
        }
        EXPECT_FALSE(file.data(*file.find("Orc", cook::Kind::MESH)).empty());
    }

    std::filesystem::remove(game.to / shared().begin()->first);
    EXPECT_EQ(game.cook().cooked, 2U) << "Both need it.";
    std::filesystem::resize_file(game.to / shared().begin()->first, 5);
    EXPECT_EQ(game.cook().cooked, 2U);

    // The new orc has other pictures. The old ones stay as long as the wolf has them, also when the wolf is broken.
    const auto before = shared();
    game.write("enemies/orc.glb", orc(30, {40, 40}).bytes());
    EXPECT_EQ(game.cook().cooked, 1U);
    EXPECT_EQ(shared().size(), 4U);
    game.write("enemies/wolf.gltf", "This is no model");
    EXPECT_EQ(build(game.from, game.to).errors.size(), 1U);
    EXPECT_EQ(shared().size(), 4U);
    std::filesystem::remove(game.from / "enemies/wolf.gltf");
    EXPECT_EQ(game.cook().removed, 3U);
    for (const auto& name : before | std::views::keys) {
        EXPECT_FALSE(shared().contains(name));
    }
}

/// Otherwise somebody who has 3,000 files waits for it in every build.
TEST(CookBuild, DoesNotReadWhatHasTheSameTimeAndSize) {
    Game game;
    ASSERT_EQ(picture(RED).size(), picture(BLUE).size());
    ASSERT_EQ(game.cook().cooked, 5U);
    const auto old = std::filesystem::last_write_time(game.from / "red.png");
    game.write("red.png", picture(BLUE));
    std::filesystem::last_write_time(game.from / "red.png", old);
    EXPECT_EQ(build(game.from, game.to).cooked, 0U);
    std::filesystem::remove(game.to / ".hashes");
    EXPECT_EQ(game.cook().cooked, 1U) << "Without them, it reads everything.";

    // A clock is not exact, so somebody can save a file twice at the same time.
    const auto now = std::filesystem::file_time_type::clock::now() + std::chrono::minutes{1};
    std::filesystem::last_write_time(game.from / "red.png", now);
    EXPECT_EQ(game.cook().cooked, 0U);
    game.write("red.png", picture(RED));
    std::filesystem::last_write_time(game.from / "red.png", now);
    EXPECT_EQ(game.cook().cooked, 1U);
}

#ifndef _WIN32
/// A disk may have a problem for a moment. That is no reason to delete the work of minutes.
TEST(CookBuild, WhatCannotBeReadIsNotGone) {
    const Game game;
    ASSERT_EQ(game.cook().cooked, 5U);
    const auto before = contentsOf(game.to);
    std::filesystem::remove(game.from / "red.png");
    std::filesystem::create_symlink("red.png", game.from / "red.png");  // Nobody can read a circle.
    const auto result = build(game.from, game.to);
    ASSERT_EQ(result.errors.size(), 1U);
    EXPECT_TRUE(result.errors[0].starts_with(fmt::format("{}: red.png cannot be opened: ", game.from))) << result.errors[0];
    EXPECT_EQ(contentsOf(game.to), before);
}

TEST(CookBuild, NewSettingsThatCannotBeReadAreAnError) {
    Game game;
    ASSERT_EQ(game.cook().cooked, 5U);
    game.write("red.png.lua", "return { mips = false }");
    std::filesystem::permissions(game.from / "red.png.lua", std::filesystem::perms::none);
    if (readFileBytes(game.from / "red.png.lua")) {
        GTEST_SKIP() << "This user may read everything.";
    }
    EXPECT_EQ(build(game.from, game.to).errors, std::vector<std::string>{"red.png.lua: this file cannot be read"});
}
#endif

/// cmake --install needs this list, because players do not need these files.
TEST(CookBuild, ListsWhatOnlyModelsNeed) {
    Game game;
    const auto list = [&] { return readFileString(game.to / ".sources").value_or("nothing"); };
    ASSERT_EQ(game.cook().cooked, 5U);
    EXPECT_EQ(list(), "enemies/wolf.bin\n");
    EXPECT_EQ(game.cook().cooked, 0U);
    EXPECT_EQ(list(), "enemies/wolf.bin\n");
    std::filesystem::remove(game.from / "enemies/wolf.gltf");
    EXPECT_EQ(game.cook().removed, 1U);
    EXPECT_EQ(list(), "");
}

TEST(CookBuild, MistakesStopNobodyElse) {
    Game game;
    ASSERT_EQ(game.cook().cooked, 5U);
    const auto before = contentsOf(game.to);
    game.write("ui/blue.png", "This is no picture");
    game.write("ui/green.png", "Neither is this");
    game.write("red.png", picture(BLUE));
    auto result = build(game.from, game.to);
    const std::vector<std::string> errors{"ui/blue.png is neither a PNG nor a JPEG file", "ui/green.png is neither a PNG nor a JPEG file"};
    EXPECT_EQ(result.errors, errors);
    EXPECT_EQ(result.cooked, 1U);
    EXPECT_EQ(contentsOf(game.to).at("ui/blue.png.cooked"), before.at("ui/blue.png.cooked")) << "The last good one stays.";
    result = build(game.from, game.to);
    EXPECT_EQ(result.errors, errors) << "Until somebody repairs it.";
    EXPECT_EQ(result.cooked, 0U);

    game.write("ui/blue.png", picture(RED));
    std::filesystem::remove(game.from / "ui/green.png");
    EXPECT_EQ(game.cook().cooked, 1U);

    game.write("cook.lua", "return {\n    { match = \"*\", lod = 1 },\n}");
    result = build(game.from, game.to);
    EXPECT_EQ(result.errors, std::vector<std::string>{"cook.lua:2: [1].lod: nothing reads this key, did you mean \"lods\"?"});
    EXPECT_EQ(contentsOf(game.to), contentsOf(game.dir / "clean")) << "Nothing happens without rules.";
}

TEST(CookBuild, SaysWhatLooksLikeAMistake) {
    Game game;
    game.write("cook.lua", "return {\n    { match = \"iu/*.png\", max_texture = 4 },\n}");
    game.write("ui/green.png.lua", "return {}");
    game.write("ui/Red Heart.png", picture(RED));
    const Log log;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
    EXPECT_TRUE(cook::buildFolder({.from = game.from, .to = game.to}).errors.empty());
    for (const auto* text : {"cook.lua:2: [1].match: no file matches \"iu/*.png\"\n", "ui/green.png.lua: there is no ui/green.png next to it\n",
                             "ui/Red Heart.png cannot be used, names of files may only have a-z"}) {
        EXPECT_TRUE(log.text().contains(text)) << text;
    }
}

/// A release needs the best quality, and nobody wants to wait for it again on the next day.
TEST(CookBuild, ABetterQualityStays) {
    Game game;
    EXPECT_EQ(game.cook(Quality::FAST).cooked, 5U);
    EXPECT_EQ(game.cook(Quality::BEST).cooked, 5U);
    EXPECT_EQ(build(game.from, game.to, Quality::FAST).cooked, 0U);
    game.write("red.png", picture(BLUE));
    EXPECT_EQ(build(game.from, game.to, Quality::FAST).cooked, 1U);
    EXPECT_EQ(game.cook(Quality::BEST).cooked, 1U);
}

TEST(CookBuild, RepairsItsFolder) {
    const Game game;
    ASSERT_EQ(game.cook().cooked, 5U);
    const auto save = [&](const std::string& name, const Bytes& bytes) {
        std::ofstream{game.to / name, std::ios::binary}.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
    };
    auto contents = contentsOf(game.to);
    auto& orc = contents["enemies/orc.glb.cooked"];
    save("enemies/orc.glb.cooked", Bytes(orc.begin(), orc.end() - 1));
    save("red.png.cooked", contents["ui/blue.png.cooked"]);
    save("ui/blue.png.cooked", {});
    save("ui/icons/red.png.cooked.tmp", {1, 2, 3});  // Somebody was stopped here.
    EXPECT_EQ(game.cook().cooked, 3U);
    save(".hashes", {1, 2, 3});
    EXPECT_EQ(game.cook().cooked, 0U);
    auto hashes = readFileBytes(game.to / ".hashes").value_or(Bytes{});
    hashes.back() ^= 1U;
    save(".hashes", hashes);
    EXPECT_EQ(game.cook().cooked, 0U);
}

/// Two builds at the same time, for example one with and one without the optimiser. The second one waits, and has nothing to do then.
TEST(CookBuild, TwoAtTheSameTime) {
    const Game game;
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 2}};
    BuildResult mine;
    BuildResult other;
    std::thread thread{[&] { other = cook::buildFolder({.from = game.from, .to = game.to}); }};
    mine = cook::buildFolder({.from = game.from, .to = game.to});
    thread.join();
    EXPECT_EQ(mine.cooked + other.cooked, 5U);
    EXPECT_TRUE(mine.errors.empty() && other.errors.empty());
}

TEST(CookBuild, FoldersThatCannotBeUsed) {
    const Game game;
    EXPECT_EQ(build(game.dir / "nowhere", game.to).errors,
              std::vector<std::string>{fmt::format("{}: there is no such folder or zip file", game.dir / "nowhere")});
    const auto errors = build(game.from, game.from / "red.png").errors;
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_TRUE(errors[0].starts_with(fmt::format("{} cannot be made: ", game.from / "red.png"))) << errors[0];
}

/// A mod may be a zip file.
TEST(CookBuild, ReadsZipFiles) {
    const Game game;
    const auto bytes = picture(RED);
    const Zip zip{{{.name = "red.png", .content = {bytes.begin(), bytes.end()}}}};
    std::ofstream{game.dir / "mod.zip", std::ios::binary} << zip.bytes;
    EXPECT_EQ(build(game.dir / "mod.zip", game.to).cooked, 1U);
    EXPECT_EQ(build(game.dir / "mod.zip", game.to).cooked, 0U);
    ASSERT_EQ(build(game.from, game.dir / "clean").cooked, 5U);
    EXPECT_EQ(contentsOf(game.to).at("red.png.cooked"), contentsOf(game.dir / "clean").at("red.png.cooked"));
}

TEST(CookBuildDeathTest, TheNextOneGoesOnAfterAStop) {
    const Game game;
    EXPECT_EXIT(
        {
            const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
            spdlog::default_logger()->sinks() = {std::make_shared<ExitSink>()};
            std::ignore = cook::buildFolder({.from = game.from, .to = game.to});
        },
        ::testing::ExitedWithCode(3), "");
    EXPECT_EQ(game.cook().cooked, 2U);
}
