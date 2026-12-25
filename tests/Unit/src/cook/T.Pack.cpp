#include <fstream>

#include "Glb.h"
#include "mle/cook/Build.h"
#include "mle/cook/Pack.h"
#include "mle/core/Jobs.h"

namespace {
using cook::Quality;
using Names = std::vector<std::string>;

/// The folder of a game, with the ones that its build makes
struct Game {
    TempDir dir;

    Game() {
        const auto glb = orc();
        write("res/cook.lua", "return { { match = \"*\", max_texture = 64 } }");
        write("res/data.lua", "return {}");
        write("res/recipes/cook.lua", "return \"This is something else\"");
        write("res/enemies/orc.gltf", glb.json("orc.bin"));
        write("res/enemies/orc.bin", glb.bin);
        write("res/enemies/orc.gltf.lua", "return { lods = 1 }");
        write("res/enemies/orc.lua", "Data.enemy.orc = {}");
        write("res/music/calm.wav", std::string(1000, 'x'));
        write("res/ui/box.frag", "source");
        write("res/ui/color.glsl", "source");
        write("shaders/ui/box.frag.spv", "compiled");
        write("shaders/ui/box.frag.spv.d", "for Ninja");
    }
    void write(const std::string& name, std::string_view content) const {
        std::filesystem::create_directories((dir / name).parent_path());
        std::ofstream{dir / name, std::ios::binary} << content;
    }
    void build(Quality quality = Quality::BEST) const {
        const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
        EXPECT_TRUE(cook::buildFolder({.from = dir / "res", .to = dir / "cooked", .quality = quality}).errors.empty());
    }
    [[nodiscard]] Names pack(u64 max_size = ZipWriter::MAX_SIZE) const {
        return cook::packFolders({.folders = {dir / "res", dir / "shaders", dir / "cooked"}, .to = dir / "out/game.zip", .max_size = max_size});
    }
    [[nodiscard]] Names namesIn(const std::string& zip) const {
        Names ret;
        for (const auto& file : listPackage(dir / "out" / zip).value_or(Package{}).files) {
            EXPECT_EQ(readPackedFile(dir / "out" / zip, file).value_or(Bytes{}).size(), file.size);
            ret.push_back(file.path.starts_with("shared/") ? "shared" : file.path);  // Their names are hashes.
        }
        return ret;
    }
};
const Names FOR_PLAYERS{"data.lua", "enemies/orc.gltf.cooked", "enemies/orc.lua", "music/calm.wav", "recipes/cook.lua", "shared",
                        "shared",   "ui/box.frag.spv",         "ui/color.glsl"};
}  // namespace

TEST(CookPack, HasOnlyWhatPlayersNeed) {
    const Game game;
    game.build();
    EXPECT_EQ(game.pack(), Names{});
    EXPECT_EQ(game.namesIn("game.zip"), FOR_PLAYERS);
}

/// Otherwise players get what nobody has seen while the game was made.
TEST(CookPack, RefusesWhatIsNotReady) {
    const Game game;
    game.write("out/game.zip", "the last one");
    std::filesystem::create_directories(game.dir / "cooked");
    const Names not_cooked{"these have no cooked file with the quality best, or an old one: enemies/orc.gltf. MLECook build --quality best makes it"};
    EXPECT_EQ(game.pack(), not_cooked);
    game.build(Quality::FAST);
    EXPECT_EQ(game.pack(), not_cooked);
    game.build();
    game.write("res/enemies/orc.gltf.lua", "return { lods = 2 }");
    EXPECT_EQ(game.pack(), not_cooked);
    game.build();
    auto cooked = readFileString(game.dir / "cooked/enemies/orc.gltf.cooked").value_or("");
    cooked.back() = as<char>(cooked.back() + 1);
    game.write("cooked/enemies/orc.gltf.cooked", cooked);
    EXPECT_EQ(game.pack(), Names{"enemies/orc.gltf.cooked: this file is damaged. Delete it, and MLECook build makes it again"});
    std::filesystem::remove(game.dir / "cooked/enemies/orc.gltf.cooked");
    game.build();
    std::filesystem::remove(game.dir / "shaders/ui/box.frag.spv");
    EXPECT_EQ(game.pack(), Names{"these shaders are not compiled: ui/box.frag. A build has them in its folder shaders"});
    for (int i = 0; i < 6; ++i) {
        game.write(fmt::format("res/ui/{}.vert", i), "source");
    }
    EXPECT_EQ(game.pack(), Names{"these shaders are not compiled: ui/0.vert, ui/1.vert, ui/2.vert, ui/3.vert, ui/4.vert and 2 more. A build has them in its "
                                 "folder shaders"});
    EXPECT_EQ(readFileString(game.dir / "out/game.zip").value_or(""), "the last one");
}

TEST(CookPack, SharedPicturesAreThereAndIntact) {
    const Game game;
    game.build();
    const auto picture = getEntriesInDirectory(game.dir / "cooked/shared").value_or(std::vector<Path>{}).at(0);
    auto text = readFileString(picture).value_or("");
    text.back() = as<char>(text.back() + 1);
    std::ofstream{picture, std::ios::binary} << text;
    const auto name = fmt::format("shared/{}", toText(picture.filename()));
    EXPECT_EQ(game.pack(), Names{fmt::format("{}: this file is damaged. Delete it, and MLECook build makes it again", name)});
    std::filesystem::remove(picture);
    EXPECT_TRUE(game.pack().at(0).starts_with("these have no cooked file with the quality best, or an old one: enemies/orc.gltf."));
    game.build();
    EXPECT_EQ(game.pack(), Names{});
}

/// Otherwise players get what was deleted.
TEST(CookPack, RefusesWhatHasNoSourceAnyMore) {
    const Game game;
    const auto picture = png({1, 1}, {vec4u8{255}});
    game.write("res/ui/gone.png", {rAs<const char*>(picture.data()), picture.size()});
    game.build();
    EXPECT_EQ(game.pack(), Names{});
    std::filesystem::remove(game.dir / "res/ui/gone.png");
    EXPECT_EQ(game.pack(), Names{"these cooked files have no source any more: ui/gone.png.cooked. MLECook build removes them"});
    game.build();
    EXPECT_EQ(game.pack(), Names{});
    std::filesystem::remove(game.dir / "res/enemies/orc.gltf");
    EXPECT_TRUE(game.pack().at(0).starts_with("these cooked files have no source any more: enemies/orc.gltf.cooked, shared/")) << game.pack().at(0);
}

/// 1.2 is another release, and no second part of 1.
TEST(CookPack, LeavesOtherZipFilesAlone) {
    const Game game;
    game.build();
    game.write("out/game.2.zip", "mine");
    EXPECT_EQ(game.pack(), Names{});
    EXPECT_EQ(readFileString(game.dir / "out/game.2.zip").value_or(""), "mine");
}

/// Zip files end at 4 GB.
TEST(CookPack, MakesSeveralFiles) {
    const Game game;
    game.build();
    const auto cooked_size = std::filesystem::file_size(game.dir / "cooked/enemies/orc.gltf.cooked");
    ASSERT_EQ(game.pack(cooked_size + 500), Names{});
    auto names = game.namesIn("game.zip");
    std::ranges::copy(game.namesIn("game.part2.zip"), std::back_inserter(names));
    EXPECT_EQ(names, FOR_PLAYERS);
    EXPECT_LE(std::filesystem::file_size(game.dir / "out/game.zip"), cooked_size + 500);

    EXPECT_EQ(game.pack(cooked_size), Names{"enemies/orc.gltf.cooked: this file is too large for a zip file"});
    EXPECT_EQ(getEntriesInDirectory(game.dir / "out").value_or(std::vector<Path>{}).size(), 2U) << "Nothing is left of it, and the old ones are still there.";
    ASSERT_EQ(game.pack(), Names{});
    EXPECT_FALSE(std::filesystem::exists(game.dir / "out/game.part2.zip")) << "It belongs to the last time.";
}
