#include <atomic>
#include <cstring>
#include <fstream>
#include <thread>

#include "TestUtils.h"
#include "mle/core/SaveFile.h"

namespace {
class SaveFileTest : public ::testing::Test {
  protected:
    TempDir dir_;
    Path path_ = dir_ / "game.save";
    Path backup_ = dir_ / "game.save.bak";

    void save(u32 version, std::string_view text) const {
        ASSERT_EQ(SaveFile::write(path_, version, std::span{rAs<const u8*>(text.data()), text.size()}), Result::OK);
    }

    static void overwrite(const Path& path, const Bytes& bytes) {
        std::ofstream{path, std::ios::binary}.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
    }

    static std::string text(const SaveFile::Loaded& loaded) { return {loaded.bytes.begin(), loaded.bytes.end()}; }
};
}  // namespace

TEST_F(SaveFileTest, ComesBack) {
    save(3, std::string_view{"half\0way", 8});
    const auto loaded = SaveFile::read(path_);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->version, 3);
    EXPECT_EQ(text(*loaded), (std::string{"half\0way", 8}));
    EXPECT_FALSE(loaded->from_backup);
}

TEST_F(SaveFileTest, MayBeEmpty) {
    save(1, "");
    const auto loaded = SaveFile::read(path_);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_TRUE(loaded->bytes.empty());
}

TEST_F(SaveFileTest, DoesNotExistYet) {
    EXPECT_EQ(SaveFile::read(path_).error(), Result::NOT_FOUND);
}

TEST_F(SaveFileTest, FallsBackWhenAnyByteIsWrong) {
    save(1, "old");
    save(2, "new");
    const auto good = readFileBytes(path_).value();
    for (usize i = 0; i < good.size(); ++i) {
        auto bad = good;
        bad[i] ^= 0x10U;
        overwrite(path_, bad);
        const auto loaded = SaveFile::read(path_);
        ASSERT_TRUE(loaded.has_value()) << "byte " << i;
        EXPECT_TRUE(loaded->from_backup) << "byte " << i;
        EXPECT_EQ(loaded->version, 1);
        EXPECT_EQ(text(*loaded), "old");
    }
}

TEST_F(SaveFileTest, FallsBackWhenCutOffAnywhere) {
    save(1, "old");
    save(2, "new");
    const auto good = readFileBytes(path_).value();
    for (usize size = 0; size < good.size(); ++size) {
        overwrite(path_, Bytes(good.begin(), good.begin() + as<isize>(size)));
        const auto loaded = SaveFile::read(path_);
        ASSERT_TRUE(loaded.has_value()) << size << " bytes left";
        EXPECT_EQ(text(*loaded), "old") << size << " bytes left";
    }
}

TEST_F(SaveFileTest, FallsBackWhenTheNewestIsMissing) {
    save(1, "old");
    save(2, "new");
    std::filesystem::remove(path_);
    const auto loaded = SaveFile::read(path_);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_TRUE(loaded->from_backup);
    EXPECT_EQ(text(*loaded), "old");
}

TEST_F(SaveFileTest, DamagedOneDoesNotReplaceTheBackup) {
    save(1, "old");
    save(2, "new");
    overwrite(path_, {1, 2, 3});
    save(3, "newest");
    EXPECT_EQ(text(SaveFile::read(path_).value()), "newest");

    overwrite(path_, {1, 2, 3});
    EXPECT_EQ(text(SaveFile::read(path_).value()), "old");
}

TEST_F(SaveFileTest, IsLostWhenNothingGoodIsLeft) {
    save(1, "only");
    overwrite(path_, {1, 2, 3});
    EXPECT_EQ(SaveFile::read(path_).error(), Result::CORRUPTED);  // There is no backup yet
    std::filesystem::rename(path_, backup_);
    EXPECT_EQ(SaveFile::read(path_).error(), Result::CORRUPTED);  // The newest one is missing
    overwrite(path_, {});
    EXPECT_EQ(SaveFile::read(path_).error(), Result::CORRUPTED);  // Both are damaged
}

// Whole files as they are on the disk, with the text "abc" and version 7. When this fails, players cannot load their saves any more.
TEST_F(SaveFileTest, KnowsItsFormat) {
    const Bytes ours{'M', 'L', 'E', 'S', 1, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0x80, 0x19, 0xB3, 0x24, 0x14, 0xF3, 'a', 'b', 'c'};
    const Bytes newer{'M', 'L', 'E', 'S', 2, 0, 0,    0,    7,    0,    0,    0,    0,    0,    0,   0,   3,  0,
                      0,   0,   0,   0,   0, 0, 0xBA, 0x8F, 0xD2, 0xA0, 0xC2, 0xAA, 0xB5, 0x49, 'a', 'b', 'c'};
    overwrite(path_, ours);
    const auto loaded = SaveFile::read(path_);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->version, 7);
    EXPECT_EQ(text(*loaded), "abc");

    // Not the backup: that is an older state of the game, and the next save would be refused.
    overwrite(path_, newer);
    overwrite(backup_, ours);
    EXPECT_EQ(SaveFile::read(path_).error(), Result::VERSION_MISMATCH);
}

TEST_F(SaveFileTest, IgnoresWhatACrashWhileWritingLeavesBehind) {
    save(1, "good");
    overwrite(dir_ / "game.save.tmp", {1, 2, 3});
    EXPECT_EQ(text(SaveFile::read(path_).value()), "good");
    save(2, "better");
    EXPECT_EQ(text(SaveFile::read(path_).value()), "better");
    EXPECT_FALSE(std::filesystem::exists(dir_ / "game.save.tmp"));
}

TEST_F(SaveFileTest, KeepsAFileFromANewerEngine) {
    save(1, "good");
    auto newer = readFileBytes(path_).value();
    newer[4] = 2;  // The format
    std::ranges::fill(std::span{newer}.subspan(24, 8), as<u8>(0));
    u64 checksum = 0xcbf29ce484222325ULL;
    for (const u8 b : newer) {
        checksum = (checksum ^ b) * 0x100000001b3ULL;
    }
    std::memcpy(&newer[24], &checksum, sizeof(checksum));
    overwrite(path_, newer);

    EXPECT_EQ(SaveFile::read(path_).error(), Result::VERSION_MISMATCH);
    EXPECT_EQ(SaveFile::write(path_, 1, Bytes{1, 2, 3}), Result::VERSION_MISMATCH);
    EXPECT_EQ(readFileBytes(path_).value(), newer);
}

TEST_F(SaveFileTest, MayBeUsedByManyThreads) {
    save(1, "first");
    std::atomic<int> writers = 2;
    const auto write = [&] {
        for (int i = 0; i < 20; ++i) {
            EXPECT_EQ(SaveFile::write(path_, 1, Bytes(50'000, 'x')), Result::OK);
        }
        --writers;
    };
    const std::jthread autosave{write};
    const std::jthread menu{write};
    while (writers > 0) {
        const auto loaded = SaveFile::read(path_);
        ASSERT_TRUE(loaded.has_value());
        ASSERT_FALSE(loaded->from_backup);
    }
}

TEST_F(SaveFileTest, FailsWithoutAFolderAndSaysSo) {
    const Bytes bytes{1, 2, 3};
    EXPECT_TRUE(isError(SaveFile::write(dir_ / "missing" / "game.save", 1, bytes)));
}
