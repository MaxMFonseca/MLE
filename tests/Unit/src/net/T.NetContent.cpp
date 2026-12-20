#include <gtest/gtest.h>

#include <fstream>

#include "TestUtils.h"
#include "mle/core/Core.h"
#include "mle/net/NetContent.h"

namespace {
using Texts = std::vector<std::string>;

void write(const Path& file, std::string_view text) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream{file, std::ios::binary} << text;
}
/// Starts a game with this folder of the user and says what it has.
NetContent contentOf(const Path& dir, const char* version = "1.0", const std::vector<std::string>& folders = {}) {
    const ScopedEnv no_user_dir{"MLE_USER_DIR", ""};
    const Core core{{.name = "Net", .user_dir = dir / "user", .version = version, .layers = {{.name = "game", .path = dir / "game"}}}};
    return NetContent::ofThisGame(folders);
}
void makeGame(const Path& dir) {
    write(dir / "game/spells/fire.lua", "return 1");
    write(dir / "game/ui/menu.lua", "return 2");
    write(dir / "game/logo.txt", "old");
    write(dir / "user/mods/bob/mod.txt", "id = bob\nversion = 1.2\n");
    write(dir / "user/mods/bob/spells/ice.new.lua", "return 3");
    write(dir / "user/mods/bob/spells/ice.lua", "return 3");
}
}  // namespace

TEST(NetContent, OnlyTheRulesCount) {
    const TempDir dir;
    makeGame(dir / "a");
    makeGame(dir / "b");
    const auto server = contentOf(dir / "a");
    EXPECT_EQ(contentOf(dir / "b").differences(server), Texts{});

    write(dir / "b/game/logo.txt", "new");  // Not a rule
    EXPECT_EQ(contentOf(dir / "b").differences(server), Texts{});
    write(dir / "b/user/mods/look/mod.txt", "id = look\n");
    write(dir / "b/user/mods/look/logo.txt", "mine");
    EXPECT_EQ(contentOf(dir / "b").differences(server), Texts{});

    write(dir / "b/game/cook.lua", "return {}");  // A release has neither this file nor the next one.
    write(dir / "b/game/spells/fire.png.lua", "return {}");
    write(dir / "a/game/two.lua", "return 1\r\n");
    write(dir / "b/game/two.lua", "return 1\n");
    EXPECT_EQ(contentOf(dir / "b").differences(contentOf(dir / "a")), Texts{});
    std::filesystem::remove(dir / "a/game/two.lua");
    std::filesystem::remove(dir / "b/game/two.lua");

    write(dir / "b/game/ui/menu.lua", "return 5");
    EXPECT_EQ(contentOf(dir / "b").differences(server), Texts{"game 1.0 has other files"});
    const auto spells = contentOf(dir / "a", "1.0", {"spells"});
    EXPECT_EQ(contentOf(dir / "b", "1.0", {"spells"}).differences(spells), Texts{});
}

TEST(NetContent, NamesWhatDiffers) {
    const TempDir dir;
    makeGame(dir / "a");
    makeGame(dir / "b");
    const auto server = contentOf(dir / "a");
    EXPECT_EQ(contentOf(dir / "b", "1.1").differences(server), Texts{"game 1.1 has to be 1.0"});
    write(dir / "b/user/mods/bob/mod.txt", "id = bob\nversion = 1.1\n");
    EXPECT_EQ(contentOf(dir / "b").differences(server), Texts{"mods/bob 1.1 has to be 1.2"});
    std::filesystem::remove_all(dir / "b/user/mods/bob");
    write(dir / "b/user/mods/carl/mod.txt", "id = carl\nversion = 3\n");
    write(dir / "b/user/mods/carl/spells/wind.lua", "return 3");
    EXPECT_EQ(contentOf(dir / "b").differences(server), (Texts{"mods/bob 1.2 is missing", "mods/carl 3 has to be off"}));

    const NetContent one{.parts = {{.name = "a"}}};
    const NetContent two{.parts = {{.name = "a", .version = "2"}}};
    EXPECT_EQ(two.differences(one), Texts{"a 2 has to be one without a version"});

    const NetContent ab{.parts = {{.name = "a"}, {.name = "b"}}};
    const NetContent ba{.parts = {{.name = "b"}, {.name = "a"}}};
    EXPECT_EQ(ab.differences(ba), Texts{"The mods are in another order"});
}
