#include <algorithm>
#include <random>

#include "World.h"
#include "Zip.h"
#include "mle/core/Package.h"

namespace {
/// Changes up to three bytes. Now and then the end is missing too, as after a download that has stopped.
std::string damaged(std::string bytes, std::mt19937& random) {
    for (u32 left = 1 + random() % 3; left > 0; --left) {
        bytes[random() % bytes.size()] = as<char>(random());
    }
    if (random() % 10 == 0) {
        bytes.resize(random() % bytes.size());
    }
    return bytes;
}

void save(const Path& path, std::string_view bytes) {
    std::filesystem::remove(path);  // Linux waits for the disk when somebody writes over an old file.
    std::ofstream{path, std::ios::binary} << bytes;
}

std::string lines(std::string_view word, usize count) {
    std::string ret;
    for (usize i = 0; i < count; ++i) {
        ret += fmt::format("{} {}\n", word, i);
    }
    return ret;
}
}  // namespace

/// Whatever is in a zip file, the program goes on, and no file is outside of it. The address sanitizer sees everything else.
TEST(DamagedFiles, ZipFiles) {
    constexpr int COUNT = 10'000;
    const TempDir dir;
    const std::vector<std::string> originals{
        Zip{{{.name = "mod.txt", .content = "id = bob\n"},
             {.name = "weapons/bow.lua", .content = lines("damage", 40)},
             {.name = "sounds/bow.wav", .content = lines("noise", 10), .is_packed = false},
             {.name = "empty.txt"}}}
            .bytes,
        Zip::real(),
    };
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    int listed = 0;
    int read = 0;
    int refused = 0;
    for (int i = 0; i < COUNT; ++i) {
        const auto zip = dir / "x.zip";
        save(zip, damaged(originals[as<usize>(i) % originals.size()], random));
        const auto package_r = listPackage(zip);
        if (!package_r) {
            EXPECT_NE(package_r.error(), "");
            continue;
        }
        ++listed;
        for (const auto& file : package_r->files) {
            const auto path = fmt::format("/{}/", file.path);
            EXPECT_FALSE(path.contains("/../") || path.contains("//") || path.contains(':') || path.contains('\\')) << file.path;
            const Log log;
            const bool is_good = readPackedFile(zip, file).has_value();
            (is_good ? read : refused) += 1;
            EXPECT_EQ(is_good, log.text().empty()) << "Whoever cannot be read needs a message";
            if (auto open_r = openPackedFile(zip, file)) {
                Bytes some(100);
                EXPECT_LE(open_r->read(3, some).value_or(0), file.size);
                EXPECT_EQ(open_r->read(u64{1} << 40U, some).value_or(0), 0U);
            }
        }
    }
    fmt::print("{} damaged zip files: {} have a list, {} of the files in them can be read, {} cannot\n", COUNT, listed, read, refused);
    EXPECT_TRUE(listed > COUNT / 10 && read > COUNT / 10 && refused > COUNT / 10) << "The damage has to be of all kinds";
}

TEST(DamagedFiles, ModFiles) {
    World w;
    w.write("user/mods/carl/mod.txt", "id = carl\n");
    const std::string original = "id = bob\nname = Bob\nversion = 1.2\ngame = 1.4\nneeds = carl 1.0, dora\nafter = eve\nauthor = Bob\nabout = Bows\n";
    std::mt19937 random{2};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    const ServiceScope<Paths> paths{Paths::CI{.user_dir = w.dir / "user"}};
    usize problems = 0;
    std::filesystem::create_directories(w.dir / "user/mods/bob");
    for (int i = 0; i < 2'000; ++i) {
        save(w.dir / "user/mods/carl/mod.txt", damaged("id = carl\nneeds = bob\n", random));
        save(w.dir / "user/mods/bob/mod.txt", damaged(original, random));
        const Log log;
        const ServiceScope<Mods> mods{Mods::CI{.folders = {w.dir / "user/mods"}, .game_version = "1.4", .marker = w.dir / "running.txt"}};
        problems += Mods::i().problems().size();
        EXPECT_LE(Mods::i().all().size(), 2U);
    }
    fmt::print("2000 starts with damaged mod.txt: {} problems\n", problems);
    EXPECT_GT(problems, 1'000U);
}

/// A file with a mistake counts as if it was not there. So the others never change, whatever is in it.
TEST(DamagedFiles, LuaFiles) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { damage = 10 }\n");
    w.start();
    const Log log;
    std::mt19937 random{3};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    const std::string original = R"lua(local base = 5
Data.weapon.club = {
	damage = base * 2,
	tags = { "big", "slow" },
	on_hit = function(enemy) return enemy.hp - base end,
}
)lua";
    usize there = 0;
    for (int i = 0; i < 500; ++i) {
        w.write("game/weapons/club.lua", damaged(original, random));
        w.update();
        EXPECT_EQ(w.eval("require(\"data\").weapon.bow"), "{ damage = 10 }");
        there += w.eval("require(\"data\").weapon.club") != "nil" ? 1 : 0;
    }
    fmt::print("500 damaged Lua files: {} still make a weapon\n", there);
    EXPECT_TRUE(there > 50 && there < 450) << "The damage has to be of all kinds";
}
