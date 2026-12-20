#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <thread>

#include "TestUtils.h"
#include "World.h"
#include "Zip.h"
#include "mle/core/Package.h"

#ifndef _WIN32
#include <unistd.h>
#endif
#ifdef __linux__
#include <linux/capability.h>
#include <sys/syscall.h>
#endif

namespace {
void save(const Path& path, std::string_view content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream{path, std::ios::binary} << content;
}

std::string manyLines(int count) {
    std::string ret;
    for (int i = 0; i < count; ++i) {
        ret += fmt::format("line {}\n", i);
    }
    return ret;
}

std::vector<std::string> namesIn(const Package& package) {
    std::vector<std::string> ret;
    std::ranges::transform(package.files, std::back_inserter(ret), &PackedFile::path);
    return ret;
}

std::string read(const Path& path, const PackedFile& file) {
    const auto bytes_r = readPackedFile(path, file);
    return bytes_r ? std::string{bytes_r->begin(), bytes_r->end()} : fmt::format("{}", bytes_r.error());
}

/// What is in there, or what is wrong with it
std::string describe(const Path& path) {
    const auto package_r = listPackage(path);
    if (!package_r) {
        return package_r.error();
    }
    std::string ret;
    for (const auto& file : package_r->files) {
        ret += fmt::format("{}: {}\n", file.path, read(path, file));
    }
    return fmt::format("{}{}", ret, fmt::join(package_r->problems, "\n"));
}

const std::string NAME_RULE = " cannot be used, names of files may only have a-z, A-Z, 0-9, _ - and .";
const std::string NO_ZIP = "this is no zip file, or only a part of one";
const std::string TOO_LARGE = "zip files of 4 GB and more do not work, make several smaller ones";
}  // namespace

TEST(Package, AFolderAndAZipFileAreTheSame) {
    const TempDir dir;
    const auto lines = manyLines(500);
    const std::vector<Zip::File> files{{.name = "weapons/bow.lua", .content = lines},
                                       {.name = "a.b-c_D9.png", .content = "x", .is_packed = false},
                                       {.name = "empty.txt"},
                                       {.name = "empty_2.txt", .is_packed = false},
                                       {.name = ".git/config", .content = "mine"},
                                       {.name = "weapons/._bow.lua", .content = "from a Mac"},
                                       {.name = "__MACOSX/a.txt", .content = "from a Mac"},
                                       {.name = ".DS_Store", .content = "from a Mac"}};
    save(dir / "files.zip", Zip{files}.bytes);
    for (const auto& file : files) {
        save(dir / "files" / file.name, file.content);
    }
    const auto expected = fmt::format("a.b-c_D9.png: x\nempty.txt: \nempty_2.txt: \nweapons/bow.lua: {}\n", lines);
    EXPECT_EQ(describe(dir / "files"), expected);
    EXPECT_EQ(describe(dir / "files.zip"), expected);
}

TEST(Package, MakesZipFiles) {
    const TempDir dir;
    const auto lines = manyLines(500);
    ZipWriter zip{dir / "files.zip"};
    const u64 expected_size = zip.sizeWith("weapons/bow.lua", lines.size());
    zip.add("weapons/bow.lua", {rAs<const u8*>(lines.data()), lines.size()});
    EXPECT_EQ(zip.sizeWith("a.txt", 0), expected_size + 30 + 5 + 46 + 5);
    zip.add("a.txt", {});
    EXPECT_EQ(zip.finish(), Result::OK);
    EXPECT_EQ(describe(dir / "files.zip"), fmt::format("a.txt: \nweapons/bow.lua: {}\n", lines));
    EXPECT_EQ(std::filesystem::file_size(dir / "files.zip"), expected_size + 30 + 5 + 46 + 5);

    // Music is read in parts.
    const auto package_r = listPackage(dir / "files.zip");
    auto file_r = openPackedFile(dir / "files.zip", package_r->files[1]);
    ASSERT_TRUE(file_r.has_value());
    Bytes some(6);
    EXPECT_EQ(file_r->read(7, some), 6U);
    EXPECT_EQ(std::string(some.begin(), some.end()), "line 1");

    EXPECT_EQ(ZipWriter{dir / "not/there.zip"}.finish(), Result::FAILED_TO_WRITE);
}

TEST(Package, ReadsWhatARealProgramHasMade) {
    const TempDir dir;
    save(dir / "real.zip", Zip::real());
    EXPECT_EQ(describe(dir / "real.zip"), fmt::format("lines.txt: {}\nmod.txt: id = bob\n\n", manyLines(50)));
}

/// Whoever packs the folder of his mod gets this folder in the zip file.
TEST(Package, AFolderAroundEverythingDoesNotCount) {
    const TempDir dir;
    save(dir / "one.zip", Zip{{{.name = "Bob/mod.txt", .content = "1"}, {.name = "Bob/icons/bob.png", .content = "2"}}}.bytes);
    save(dir / "any_name.zip",
         Zip{{{.name = "Bob's B\u00F6gen 1.2./mod.txt", .content = "1"}, {.name = "Bob's B\u00F6gen 1.2./icons/bob.png", .content = "2"}}}.bytes);
    save(dir / "tar.zip", Zip{{{.name = "./"}, {.name = "./Bob/mod.txt", .content = "1"}, {.name = "./Bob/icons/bob.png", .content = "2"}}}.bytes);
    save(dir / "two.zip", Zip{{{.name = "Bob/mod.txt", .content = "1"}, {.name = "icons/bob.png", .content = "2"}}}.bytes);
    save(dir / "no_mod.zip", Zip{{{.name = "ice/ice.png", .content = "1"}}}.bytes);
    for (const auto* name : {"one.zip", "any_name.zip", "tar.zip"}) {
        EXPECT_EQ(describe(dir / name), "icons/bob.png: 2\nmod.txt: 1\n") << name;
    }
    EXPECT_EQ(describe(dir / "two.zip"), "Bob/mod.txt: 1\nicons/bob.png: 2\n");
    EXPECT_EQ(describe(dir / "no_mod.zip"), "ice/ice.png: 1\n");
}

/// Music is read in parts, so nobody can compare the checksum of all of it. The Workshop may put a new version there while the game runs.
TEST(Package, ReadsNothingFromAnotherZipFile) {
    const TempDir dir;
    const auto zip = [](char c) { return Zip{{{.name = "music.wav", .content = std::string(1000, c), .is_packed = false}}}.bytes; };
    save(dir / "x.zip", zip('a'));
    const auto package_r = listPackage(dir / "x.zip");
    ASSERT_TRUE(package_r.has_value());
    EXPECT_TRUE(openPackedFile(dir / "x.zip", package_r->files[0]).has_value());
    save(dir / "x.zip", zip('b'));
    EXPECT_FALSE(openPackedFile(dir / "x.zip", package_r->files[0]).has_value());
}

TEST(Package, NamesThatCannotBeUsed) {
    const TempDir dir;
    // Bögen in Unicode, and in the encoding of an old Windows
    save(dir / "bad.zip", Zip{{{.name = "../x.txt"},
                               {.name = "/abs.txt"},
                               {.name = R"(C:\x.txt)"},
                               {.name = "a//b.txt"},
                               {.name = "a/../../b.txt"},
                               {.name = "a/./b.txt"},
                               {.name = "Mein Bogen.png"},
                               {.name = "B\u00F6gen.png"},
                               {.name = "B\xF6gen.png"},
                               {.name = "end."},
                               {.name = "ends./x.txt"},
                               {.name = std::string("zero\0.txt", 9)},
                               {.name = "del\x7F.txt"},
                               {.name = "ok.txt", .content = "ok"},
                               {.name = R"(dir\win.txt)", .content = "ok"},
                               {.name = "folder/"},
                               {.name = ""}}}
                              .bytes);
    std::vector<std::string> expected{"../x.txt",   "/abs.txt",  "C:/x.txt", "a//b.txt",    "a/../../b.txt", "a/./b.txt", "Mein Bogen.png",
                                      "B??gen.png", "B?gen.png", "end.",     "ends./x.txt", "zero?.txt",     "del?.txt"};
    std::ranges::for_each(expected, [](auto& name) { name += NAME_RULE; });
    std::ranges::sort(expected);
    EXPECT_EQ(describe(dir / "bad.zip"), fmt::format("dir/win.txt: ok\nok.txt: ok\n{}", fmt::join(expected, "\n")));

    save(dir / "bad/Mein Bogen.png", "x");
    save(dir / "bad/Mein Ordner/x.png", "x");
    save(dir / Path{u8"bad/B\u00F6gen.png"}, "x");
    save(dir / "bad/ok.txt", "ok");
    expected = {"B??gen.png", "Mein Bogen.png", "Mein Ordner"};
#ifndef _WIN32
    save(dir / "bad/bad\xFF\xFEname.txt", "x");
    expected.emplace_back("bad??name.txt");
#endif
    std::ranges::for_each(expected, [](auto& name) { name += NAME_RULE; });
    EXPECT_EQ(describe(dir / "bad"), fmt::format("ok.txt: ok\n{}", fmt::join(expected, "\n")));
}

TEST(Package, SaysWhatIsWrongWithAZipFile) {
    const TempDir dir;
    const Zip good{{{.name = "mod.txt", .content = "id = bob\n"},
                    {.name = "weapons/bow.lua", .content = manyLines(300)},
                    {.name = "stored.txt", .content = "abc", .is_packed = false}}};
    const auto bow = good.entries[1];
    const auto stored = good.entries[2];
    const auto rare = [](std::string_view name) { return fmt::format("{} is encrypted or packed in a rare way, make a normal zip file", name); };
    const auto check = [&](const std::string& content, const std::string& expected) {
        save(dir / "x.zip", content);
        EXPECT_EQ(describe(dir / "x.zip"), expected);
    };
    const auto changed = [&](usize place, auto number) { return Zip{good}.set(place, number).bytes; };

    EXPECT_EQ(describe(dir / "nowhere.zip"), "there is no such folder or zip file");
    check("", NO_ZIP);
    check("this is my mod", NO_ZIP);
    check("PK\5\6", NO_ZIP);
    check(good.bytes.substr(0, good.bytes.size() / 2), NO_ZIP);
    check(good.bytes.substr(0, good.bytes.size() - 1), NO_ZIP);
    check(good.bytes.substr(100), NO_ZIP);

    // The list of files
    check(changed(good.end + Zip::LIST_SIZE, 0xFFFF'FF00U), NO_ZIP);  // It needs 4 GB, it says.
    check(changed(good.end + Zip::LIST_SIZE, as<u32>(good.end - good.entries[0] - 1)), NO_ZIP);
    check(changed(good.end + Zip::LIST_OFFSET, 7U), NO_ZIP);
    check(changed(good.end + Zip::LIST_OFFSET, 0xFFFF'FFFFU), TOO_LARGE);
    check(changed(bow, 0U), NO_ZIP);

    // One file in it
    check(changed(bow + Zip::FLAGS, u16{1}), rare("weapons/bow.lua"));
    check(changed(bow + Zip::METHOD, u16{14}), rare("weapons/bow.lua"));
    check(changed(bow + Zip::PACKED_SIZE, 0xFFFF'FFFFU), TOO_LARGE);
    check(changed(bow + Zip::SIZE, 0xFFFF'FFFFU), TOO_LARGE);
    check(changed(bow + Zip::OFFSET, 0xFFFF'FFFFU), TOO_LARGE);
    check(changed(bow + Zip::SIZE, 2'000'000'000U), NO_ZIP);  // Nothing packs that well, so it is a trap.
    check(changed(bow + Zip::SIZE, 3'000'000'000U), NO_ZIP);
    check(changed(bow + Zip::PACKED_SIZE, 1'000'000U), NO_ZIP);
    check(changed(bow + Zip::OFFSET, 4'000'000'000U), NO_ZIP);
    check(changed(stored + Zip::SIZE, 4U), NO_ZIP);

    // A comment at the end is fine, and one that looks like a zip file is not the end.
    auto comment = good;
    comment.set(good.end + 20, u16{500}).bytes += std::string(500, 'x');
    save(dir / "x.zip", comment.bytes);
    EXPECT_EQ(namesIn(listPackage(dir / "x.zip").value_or(Package{})), (std::vector<std::string>{"mod.txt", "stored.txt", "weapons/bow.lua"}));
}

/// The list of a zip file is right, but what it says is not in there. Or somebody replaces the file while the program runs.
TEST(Package, NoticesThatTheContentIsWrong) {
    World w;  // For the log
    const auto path = w.dir / "x.zip";
    const Zip good{{{.name = "mod.txt", .content = "id = bob\n"},
                    {.name = "bow.lua", .content = manyLines(300)},
                    {.name = "stored.txt", .content = "abc", .is_packed = false}}};
    const auto bow = good.entries[1];
    w.start();
    const auto expect_broken = [&](const std::string& content, std::string_view file) {
        save(path, content);
        const auto package_r = listPackage(path);
        ASSERT_TRUE(package_r.has_value()) << package_r.error();
        const auto it = std::ranges::find(package_r->files, file, &PackedFile::path);
        ASSERT_NE(it, package_r->files.end());
        const Log log;
        EXPECT_EQ(readPackedFile(path, *it).error_or(Result::OK), Result::CORRUPTED);
        EXPECT_EQ(w.shortened(log.text()), fmt::format("x.zip is broken or has changed since the start of the program: {}\n", file));
    };
    expect_broken(Zip{good}.set(bow + Zip::SUM, 7U).bytes, "bow.lua");
    expect_broken(Zip{good}.set(bow + Zip::SIZE, 10U).bytes, "bow.lua");
    expect_broken(Zip{good}.set(bow + Zip::SIZE, 5000U).bytes, "bow.lua");
    expect_broken(Zip{good}.set(bow + Zip::PACKED_SIZE, 20U).bytes, "bow.lua");
    expect_broken(Zip{good}.set(good.entries[2] + Zip::SUM, 7U).bytes, "stored.txt");

    save(path, good.bytes);
    const auto files = listPackage(path).value_or(Package{}).files;
    ASSERT_EQ(files.size(), 3U);
    for (const auto& content : {std::string{"x"}, Zip{{{.name = "other.txt", .content = manyLines(5000), .is_packed = false}}}.bytes}) {
        save(path, content);
        const Log log;
        EXPECT_EQ(readPackedFile(path, files[0]).error_or(Result::OK), Result::CORRUPTED);
        EXPECT_EQ(w.shortened(log.text()), "x.zip is broken or has changed since the start of the program\n");
    }
    std::filesystem::remove(path);
    EXPECT_EQ(readPackedFile(path, files[0]).error_or(Result::OK), Result::FAILED_TO_OPEN);
}

TEST(Package, OfTwoFilesWithOneNameTheFirstCounts) {
    const TempDir dir;
    save(dir / "twice.zip",
         Zip{{{.name = "x.txt", .content = "first"}, {.name = "a.txt"}, {.name = "x.txt", .content = "second"}, {.name = "x.txt", .content = "third"}}}.bytes);
    EXPECT_EQ(describe(dir / "twice.zip"), "a.txt: \nx.txt: first\n");
}

/// The three kinds of files, each on a thread of its own: loose, stored in a zip file and packed.
TEST(Package, ReadsParts) {
    const TempDir dir;
    const auto content = manyLines(500);
    const std::vector<Zip::File> files{{.name = "packed.txt", .content = content}, {.name = "stored.txt", .content = content, .is_packed = false}};
    save(dir / "loose/loose.txt", content);
    save(dir / "x.zip", Zip{files}.bytes);
    std::vector<std::thread> threads;
    for (const auto& path : {dir / "loose", dir / "x.zip"}) {
        for (const auto& file : listPackage(path).value_or(Package{}).files) {
            threads.emplace_back([&content, path, file] {
                auto open_r = openPackedFile(path, file);
                ASSERT_TRUE(open_r.has_value()) << file.path;
                EXPECT_EQ(open_r->size(), content.size()) << file.path;
                for (const u64 at : {u64{0}, u64{7}, u64{1000}, content.size() - 5, content.size(), content.size() + 5, u64{1} << 40U}) {
                    Bytes some(20);
                    const auto size_r = open_r->read(at, some);
                    ASSERT_TRUE(size_r.has_value()) << file.path;
                    const auto expected = content.substr(std::min<usize>(at, content.size()), 20);
                    EXPECT_EQ(std::string(some.begin(), some.begin() + as<isize>(*size_r)), expected) << file.path << " at " << at;
                }
            });
        }
    }
    EXPECT_EQ(threads.size(), 3U);
    std::ranges::for_each(threads, &std::thread::join);
}

/// Between the look at a folder and the moment when somebody reads, anything can happen.
TEST(Package, AFileMayBeGone) {
    const TempDir dir;
    save(dir / "files/a.txt", "a");
    save(dir / "files/b.txt", "b");
    const auto files = listPackage(dir / "files").value_or(Package{}).files;
    ASSERT_EQ(files.size(), 2U);
    std::filesystem::remove(dir / "files/a.txt");
    std::filesystem::remove(dir / "files/b.txt");
    std::filesystem::create_directory(dir / "files/b.txt");
    for (const auto& file : files) {
        EXPECT_EQ(readPackedFile(dir / "files", file).error_or(Result::OK), Result::FAILED_TO_OPEN) << file.path;
    }
    EXPECT_FALSE(openPackedFile(dir / "files", files[0]).has_value());
}

#ifndef _WIN32
TEST(Package, DoesNotFollowLinksToFolders) {
    const TempDir dir;
    save(dir / "files/a/x.txt", "x");
    save(dir / "secret/secret.txt", "secret");
    std::filesystem::create_directory_symlink(dir / "files", dir / "files/a/circle");
    std::filesystem::create_directory_symlink(dir / "secret", dir / "files/out");
    std::filesystem::create_symlink(dir / "files/a/x.txt", dir / "files/link.txt");
    std::filesystem::create_symlink(dir / "nowhere", dir / "files/broken.txt");
    std::filesystem::create_symlink("loop.txt", dir / "files/loop.txt");
    EXPECT_EQ(describe(dir / "files"),
              fmt::format("a/x.txt: x\nlink.txt: x\na/circle is a link to a folder, and MLE does not follow links\nloop.txt cannot be opened: {}\n"
                          "out is a link to a folder, and MLE does not follow links",
                          std::make_error_code(std::errc::too_many_symbolic_link_levels).message()));
    // The folder itself may be a link, so that somebody can work on a mod elsewhere.
    std::filesystem::create_directory_symlink(dir / "secret", dir / "link");
    EXPECT_EQ(describe(dir / "link"), "secret.txt: secret\n");
}
#endif

#ifdef __linux__
namespace {
/// Tests often run as root, who may read everything. This thread may not while the object is there.
class WithoutRootRights final {
  public:
    MLE_NO_COPY_MOVE(WithoutRootRights)

    WithoutRootRights() {
        syscall(SYS_capget, &header_, before_.data());
        auto less = before_;
        less[0].effective &= ~((1U << CAP_DAC_OVERRIDE) | (1U << CAP_DAC_READ_SEARCH));
        syscall(SYS_capset, &header_, less.data());
    }
    ~WithoutRootRights() { syscall(SYS_capset, &header_, before_.data()); }

  private:
    __user_cap_header_struct header_{.version = _LINUX_CAPABILITY_VERSION_3, .pid = 0};
    std::array<__user_cap_data_struct, 2> before_{};
};
}  // namespace

TEST(Package, SaysWhatNobodyMayRead) {
    constexpr auto NONE = std::filesystem::perms::none;
    const TempDir dir;
    save(dir / "files/open.txt", "open");
    save(dir / "files/secret.txt", "secret");
    save(dir / "files/locked/x.txt", "x");
    save(dir / "all/x.txt", "x");
    save(dir / "names/x.txt", "x");
    save(dir / "x.zip", Zip::real());
    std::filesystem::permissions(dir / "names", std::filesystem::perms::owner_read);
    for (const auto* name : {"files/secret.txt", "files/locked", "all", "x.zip"}) {
        std::filesystem::permissions(dir / name, NONE);
    }
    {
        const WithoutRootRights rights;
        EXPECT_EQ(describe(dir / "files"), "open.txt: open\nsecret.txt: FAILED_TO_OPEN\nlocked/ cannot be opened: Permission denied");
        EXPECT_EQ(describe(dir / "all"), "this folder cannot be opened: Permission denied");
        EXPECT_EQ(describe(dir / "names"), "x.txt cannot be opened: Permission denied") << "Only the names of its files";
        EXPECT_EQ(describe(dir / "x.zip"), "this file cannot be opened");
        EXPECT_EQ(listPackage(dir / "files")->unread, "locked/ cannot be opened: Permission denied");
    }
    std::filesystem::permissions(dir / "files/locked", std::filesystem::perms::owner_all);
    std::filesystem::permissions(dir / "all", std::filesystem::perms::owner_all);
    std::filesystem::permissions(dir / "names", std::filesystem::perms::owner_all);
}

/// For example a folder in the network
TEST(Package, AFolderThatCannotBeOpenedForAMomentKeepsItsFiles) {
    const WithoutRootRights rights;
    World w;
    w.write("game/bow.txt", "bow");
    w.write("user/mods/bob.zip", Zip{{{.name = "mod.txt", .content = "id = bob\n"}}}.bytes);
    w.start();
    const Log log;
    for (const auto* name : {"game", "user/mods/bob.zip"}) {
        std::filesystem::permissions(w.dir / name, std::filesystem::perms::none);
    }
    EXPECT_TRUE(w.update().empty());
    EXPECT_TRUE(w.update().empty());
    EXPECT_TRUE(Files::i().has("bow.txt") && Files::i().has("mod.txt"));
    EXPECT_EQ(log.text(), "game: this folder cannot be opened: Permission denied\nmods/bob: this file cannot be opened\n");
    std::filesystem::permissions(w.dir / "game", std::filesystem::perms::owner_all);
    EXPECT_TRUE(w.update().empty());
}
#endif
