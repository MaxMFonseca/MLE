#include <fstream>

#include "TestUtils.h"
#include "mle/core/Paths.h"

namespace {
class PathsTest : public ::testing::Test {
  protected:
    TempDir dir_;
    ScopedEnv no_user_dir_{"MLE_USER_DIR", ""};
};
}  // namespace

TEST_F(PathsTest, TheProgramKnowsItsFolder) {
    const ServiceScope<Paths> paths{Paths::CI{.user_dir = dir_.path()}};
    EXPECT_TRUE(Paths::i().exe().is_absolute());
    EXPECT_TRUE(std::filesystem::exists(Paths::i().exe() / "layers.txt"));
}

TEST_F(PathsTest, UserFolderIsReadyToUse) {
    const auto user = dir_ / "new" / "folder";
    const ServiceScope<Paths> paths{Paths::CI{.user_dir = user}};
    EXPECT_EQ(Paths::i().user(), user);
    for (const auto& folder : {Paths::i().user(), Paths::i().saves(), Paths::i().mods(), Paths::i().logs(), Paths::i().crashes()}) {
        EXPECT_TRUE(std::filesystem::is_directory(folder)) << folder;
    }
}

TEST_F(PathsTest, EnvironmentWins) {
    const ScopedEnv env{"MLE_USER_DIR", (dir_ / "env").string()};
    const ServiceScope<Paths> paths{Paths::CI{.user_dir = dir_ / "code"}};
    EXPECT_EQ(Paths::i().user(), dir_ / "env");
}

TEST_F(PathsTest, EveryGameHasItsOwnFolder) {
#ifdef _WIN32
    const ScopedEnv env{"APPDATA", dir_.path().string()};
#else
    const ScopedEnv env{"XDG_DATA_HOME", dir_.path().string()};
#endif
    const ServiceScope<Paths> paths{Paths::CI{.org = "Somebody", .name = "Some Game"}};
    EXPECT_EQ(Paths::i().user(), dir_ / "Somebody" / "Some Game");
}

#ifndef _WIN32
TEST_F(PathsTest, DefaultIsInTheHomeFolder) {
    const ScopedEnv home{"HOME", dir_.path().string()};
    for (const auto* data : {"", "a/relative/one/does/not/count"}) {
        const ScopedEnv env{"XDG_DATA_HOME", data};
        const ServiceScope<Paths> paths{Paths::CI{.org = "Somebody", .name = "Some Game"}};
        EXPECT_EQ(Paths::i().user(), dir_ / ".local" / "share" / "Somebody" / "Some Game");
    }
}
#endif

TEST_F(PathsTest, FallsBackWhenTheUserFolderCannotBeUsed) {
    std::ofstream{dir_ / "file"} << "not a folder";
    const ServiceScope<Paths> paths{Paths::CI{.user_dir = dir_ / "file" / "folder"}};
    EXPECT_EQ(Paths::i().user(), Paths::i().exe() / "user");
    EXPECT_TRUE(std::filesystem::is_directory(Paths::i().saves()));
    // The folder stays: another run of this program may be using it right now.
}
