#include <chrono>
#include <fstream>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/utils/File.h"

#ifndef _WIN32
namespace {
std::function<int()> on_fsync_ = [] { return 0; };
}  // namespace

// Replaces the one of the system, because a test can neither fill the disk nor pull the plug.
extern "C" int fsync(int /*fd*/) {
    return on_fsync_();
}

TEST(File, IsOnTheDiskBeforeItReplacesTheOldOne) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "f", "old"), Result::OK);
    std::vector<std::string> seen;
    const auto before = std::exchange(on_fsync_, [&] {
        seen.push_back(readFileString(dir / "f").value());
        return 0;
    });
    EXPECT_EQ(writeFileAtomic(dir / "f", "new"), Result::OK);
    on_fsync_ = before;
    EXPECT_EQ(seen, (std::vector<std::string>{"old", "new"}));  // First the content, then the folder with the new name
}

TEST(File, ChangesNothingWhenTheDiskIsFull) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "f", "old"), Result::OK);
    const auto before = std::exchange(on_fsync_, [] { return -1; });
    EXPECT_EQ(writeFileAtomic(dir / "f", "new", dir / "f.bak"), Result::FAILED_TO_WRITE);
    on_fsync_ = before;
    EXPECT_EQ(readFileString(dir / "f").value(), "old");
    EXPECT_EQ(getEntriesInDirectory(dir.path())->size(), 1U);  // No backup, and no half written file
}
#endif

TEST(File, ReadsEveryByte) {
    const TempDir dir;
    Bytes bytes(100'000);
    for (usize i = 0; i < bytes.size(); ++i) {
        bytes[i] = as<u8>(i * 7);
    }
    ASSERT_EQ(writeFileAtomic(dir / "data.bin", bytes), Result::OK);
    EXPECT_EQ(readFileBytes(dir / "data.bin").value(), bytes);

    ASSERT_EQ(writeFileAtomic(dir / "empty", Bytes{}), Result::OK);
    EXPECT_TRUE(readFileBytes(dir / "empty").value().empty());
}

TEST(File, KeepsLineEndings) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "text", "a\r\nb\n\x1a"), Result::OK);
    EXPECT_EQ(readFileString(dir / "text").value(), "a\r\nb\n\x1a");
}

TEST(File, TakesNamesInEveryLanguage) {
    const TempDir dir;
    const auto path = dir / Path{u8"Łódź 世界 🌍.txt"};
    ASSERT_EQ(writeFileAtomic(path, "found"), Result::OK);
    EXPECT_EQ(readFileString(path).value(), "found");
    EXPECT_EQ(getEntriesInDirectory(dir.path()).value(), std::vector<Path>{path});
}

TEST(File, ReportsWhatCannotBeRead) {
    const TempDir dir;
    EXPECT_EQ(readFileBytes(dir / "missing").error(), Result::FAILED_TO_OPEN);
    EXPECT_EQ(readFileBytes(dir.path()).error(), Result::FAILED_TO_OPEN);
    EXPECT_EQ(getEntriesInDirectory(dir / "missing").error(), Result::FAILED_TO_OPEN);
#ifdef __linux__
    EXPECT_EQ(readFileBytes("/proc/self/mem").error(), Result::FAILED_TO_OPEN);  // Opens, but cannot be read
#endif
}

#ifdef __linux__
TEST(File, ReadsFilesThatDoNotKnowTheirSize) {
    const auto text = readFileString("/proc/self/status");
    ASSERT_TRUE(text.has_value());
    EXPECT_NE(text->find("VmRSS"), std::string::npos);
}
#endif

TEST(File, ReplacesInOneStep) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "f", "a long first version"), Result::OK);
    ASSERT_EQ(writeFileAtomic(dir / "f", "second"), Result::OK);
    EXPECT_EQ(readFileString(dir / "f").value(), "second");
    EXPECT_EQ(getEntriesInDirectory(dir.path())->size(), 1U);  // Nothing else is left behind
}

TEST(File, ReplacesAFileThatSomebodyReads) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "f", "old"), Result::OK);
    std::ifstream reader{dir / "f"};
    const std::jthread closes{[&reader] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        reader.close();
    }};
    EXPECT_EQ(writeFileAtomic(dir / "f", "new", dir / "f.bak"), Result::OK);
    EXPECT_EQ(readFileString(dir / "f").value(), "new");
    EXPECT_EQ(readFileString(dir / "f.bak").value(), "old");
}

TEST(File, ChangesNothingWhenWritingFails) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "f", "old"), Result::OK);
    std::filesystem::create_directory(dir / "f.tmp");  // In the way
    EXPECT_TRUE(isError(writeFileAtomic(dir / "f", "new", dir / "f.bak")));
    EXPECT_EQ(readFileString(dir / "f").value(), "old");
    EXPECT_FALSE(std::filesystem::exists(dir / "f.bak"));
}

TEST(File, DoesNotReplaceAFolder) {
    const TempDir dir;
    std::filesystem::create_directory(dir / "f");
    EXPECT_EQ(writeFileAtomic(dir / "f", "new"), Result::FAILED_TO_WRITE);
    EXPECT_FALSE(std::filesystem::exists(dir / "f.tmp"));
}

TEST(File, KeepsABackup) {
    const TempDir dir;
    ASSERT_EQ(writeFileAtomic(dir / "f", "1", dir / "f.bak"), Result::OK);
    EXPECT_FALSE(std::filesystem::exists(dir / "f.bak"));
    ASSERT_EQ(writeFileAtomic(dir / "f", "2", dir / "f.bak"), Result::OK);
    ASSERT_EQ(writeFileAtomic(dir / "f", "3", dir / "f.bak"), Result::OK);
    EXPECT_EQ(readFileString(dir / "f").value(), "3");
    EXPECT_EQ(readFileString(dir / "f.bak").value(), "2");
}

TEST(File, ListsSubfoldersOnlyWhenAsked) {
    const TempDir dir;
    std::filesystem::create_directories(dir / "a" / "b");
    std::ofstream{dir / "a" / "b" / "deep"} << "x";
    EXPECT_EQ(getEntriesInDirectory(dir.path())->size(), 1U);
    EXPECT_EQ(getEntriesInDirectory(dir.path(), true)->size(), 3U);
}
