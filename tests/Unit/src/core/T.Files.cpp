#include <algorithm>
#include <atomic>
#include <regex>
#include <thread>

#include "TestUtils.h"
#include "World.h"
#include "Zip.h"
#include "mle/core/Console.h"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

namespace {
using Names = std::vector<std::string>;

/// The files with this name, from the highest to the lowest
Names labels(std::string_view name) {
    Names ret;
    std::ranges::transform(Files::i().find(name), std::back_inserter(ret), &Files::File::label);
    return ret;
}
}  // namespace

TEST(Files, TheHighestLayerCounts) {
    World w;
    w.layers.push_back({.name = "dlc/ice", .path = w.dir / "dlc/ice"});
    w.write("game/icons/logo.png", "game");
    w.write("game/icons/gold.png", "game");
    w.write("game/mle/fonts/JetBrainsMonoNerdFont-Regular.ttf", "another font");
    w.write("dlc/ice/icons/logo.png", "ice");
    w.mod("bob", "icons/logo.png", "bob");
    w.mod("carl", "icons/logo.png", "carl");
    w.start();
    EXPECT_EQ(World::text("icons/logo.png"), "carl");
    EXPECT_EQ(World::text("icons/gold.png"), "game");
    EXPECT_EQ(World::text("mle/fonts/JetBrainsMonoNerdFont-Regular.ttf"), "another font") << "A game can replace the files of the engine";
    EXPECT_EQ(labels("icons/logo.png"), (Names{"mods/carl/icons/logo.png", "mods/bob/icons/logo.png", "dlc/ice/icons/logo.png", "icons/logo.png"}));

    auto file_r = Files::i().open("icons/logo.png");
    ASSERT_TRUE(file_r.has_value());
    Bytes some(10);
    EXPECT_EQ(file_r->read(1, some), 3U);
    EXPECT_EQ(Files::i().list("icons", ".png"), (Names{"icons/gold.png", "icons/logo.png"}));
    EXPECT_EQ(Files::i().list("icons", ".wav"), Names{});
    EXPECT_EQ(Files::i().list("icon"), Names{}) << "Only whole names of folders";
}

/// ui/rect.frag.spv is ui/rect.frag in another form. Tools write it into the same folder, or into another one that is the same layer.
TEST(Files, WhatToolsMakeHasTheNameOfItsSource) {
    World w;
    w.write("game/ui/rect.frag", "source");
    w.write("game/ui/rect.frag.spv", "made in the same folder");
    w.write("game/ui/line.frag", "source");
    w.write("made/ui/line.frag.spv", "made");
    w.mod("bob", "ui/line.frag", "source of bob");
    w.mod("carl", "ui/rect.frag", "source of carl");
    w.mod("carl", "ui/rect.frag.spv", "made by carl");
    w.write("game/ui/logo.png", "source");
    w.write("made/ui/logo.png.cooked", "cooked");
    w.layers.push_back({.name = "game", .path = w.dir / "made"});
    w.start();
    EXPECT_EQ(World::text("ui/rect.frag"), "made by carl");
    EXPECT_EQ(World::text("ui/logo.png"), "cooked");
    EXPECT_EQ(World::text("ui/line.frag"), "source of bob") << "The file of a mod wins, although the one of the game is made already";
    EXPECT_EQ(labels("ui/rect.frag"), (Names{"mods/carl/ui/rect.frag.spv", "mods/carl/ui/rect.frag", "ui/rect.frag.spv", "ui/rect.frag"}));
    EXPECT_FALSE(Files::i().has("ui/rect.frag.spv"));
    EXPECT_EQ(Files::i().list("ui"), (Names{"ui/line.frag", "ui/logo.png", "ui/rect.frag"}));
    EXPECT_EQ(w.problems(), "");
}

TEST(Files, NamesThatFindNothing) {
    World w;
    w.write("game/a/b.txt", "x");
    w.write("game/a/long_bow.lua", "return 1\n");
    w.write("game/a/war_club.png", "x");
    w.write("game/icons/logo.png", "x");
    w.write("game/Fonts/a.ttf", "x");
    w.write("game/other/a.ttf", "x");
    w.write("secret.txt", "secret");
    w.start();
    for (const std::string name :
         {"", "/", "a", "a/", "a//b.txt", "/a/b.txt", "./a/b.txt", "a/../a/b.txt", "../secret.txt", "a\\b.txt", "A/b.txt", "a/B.txt", "a/b.txt ", "a/b.txt."}) {
        EXPECT_FALSE(Files::i().has(name)) << name;
        EXPECT_EQ(Files::i().read(name).error_or(Result::OK), Result::NOT_FOUND) << name;
        EXPECT_FALSE(Files::i().open(name).has_value()) << name;
    }
    EXPECT_EQ(World::text(toText(w.dir / "secret.txt")), "nothing");

    const std::vector<std::pair<std::string, std::string>> cases{
        {"A/b.txt", ", did you mean \"a/b.txt\"?"},
        {"a/B.txt", ", did you mean \"a/b.txt\"?"},
        {"a/b.text", ", did you mean \"a/b.txt\"?"},
        {"sounds/logo.png", ", did you mean \"icons/logo.png\"?"},
        {"fonts/a.ttf", ", did you mean \"Fonts/a.ttf\"?"},
        {"c/x.png", ""},
        // A Lua file is only offered for a Lua file, because pictures and models lie next to them.
        {"a/long_bow.png", ""},
        {"a/war_club.lua", ""},
        {"a/long_bo.lua", ", did you mean \"a/long_bow.lua\"?"},
        {"a/war_club.jpg", ", did you mean \"a/war_club.png\"?"},
    };
    for (const auto& [name, rest] : cases) {
        const Log log;
        EXPECT_FALSE(Files::i().read(name).has_value());
        EXPECT_EQ(log.text(), fmt::format("there is no file \"{}\"{}\n", name, rest));
    }
}

TEST(Files, LayersOfAProgram) {
    World w;
    w.start();
    const auto elsewhere = w.dir / Path{u8"work/Mein Spiel \u00FC"};
    std::filesystem::create_directories(elsewhere);
    std::filesystem::create_directories(w.dir / "app/engine/mle");
    std::filesystem::create_directories(w.dir / "app/game");
    w.write("app/layers.txt",
            fmt::format("# The lowest comes first\n\nmle = engine\r\ngame = {}\ngame = game\nnonsense\ndlc/ice = dlc/ice\ngame = gone\n", elsewhere));
    const Log log;
    const auto layers = Files::readLayers(w.dir / "app/layers.txt");
    ASSERT_EQ(layers.size(), 3U);
    EXPECT_EQ(layers[0].name, "mle");
    EXPECT_EQ(layers[0].path, w.dir / "app/engine");
    EXPECT_FALSE(layers[0].watched);
    EXPECT_EQ(layers[1].name, "game");
    EXPECT_EQ(layers[1].path, elsewhere);
    EXPECT_TRUE(layers[1].watched) << "Somebody develops there";
    EXPECT_EQ(layers[2].name, "game");
    EXPECT_EQ(layers[2].path, w.dir / "app/game");
    EXPECT_TRUE(Files::readLayers(w.dir / "nowhere/layers.txt").empty());
    EXPECT_EQ(w.shortened(log.text()),
              "app/layers.txt:6: expected a line like \"game = res\", got \"nonsense\"\n"
              "dlc/ice is not there\n"
              "The files of the game are not complete: app/gone is missing\n"
              "There is no nowhere/layers.txt. It says where the files of the game are\n");
}

TEST(Files, SaysWhatItCannotUse) {
    World w;
    for (const auto* name : {"dlc/gone", "dlc/text", "dlc/large", "dlc/packed"}) {
        w.layers.push_back({.name = name, .path = w.dir / name});
    }
    const Zip zip{{{.name = "x.txt", .content = "x"}}};
    w.write("game/ok.txt", "x");
    w.write("game/icons/Mein Bogen.png", "x");
    w.write("dlc/text", "no zip file");
    w.write("dlc/large", Zip{zip}.set(zip.end + Zip::LIST_OFFSET, 0xFFFF'FFFFU).bytes);
    w.write("dlc/packed", Zip{zip}.set(zip.entries[0] + Zip::METHOD, u16{14}).bytes);
    w.start();
    EXPECT_EQ(Files::i().problems(), (Names{"game: icons/Mein Bogen.png cannot be used, names of files may only have a-z, A-Z, 0-9, _ - and .",
                                            "dlc/gone: there is no such folder or zip file", "dlc/text: this is no zip file, or only a part of one",
                                            "dlc/large: zip files of 4 GB and more do not work, make several smaller ones",
                                            "dlc/packed: x.txt is encrypted or packed in a rare way, make a normal zip file"}));
    EXPECT_TRUE(Files::i().has("ok.txt"));

    // Such a file that is new while the game runs gets a message too, but only once.
    w.write("game/icons/K\u00F6cher.png", "x");
    w.write("game/ok.txt", "changed");
    const Log log;
    w.update();
    w.write("game/ok.txt", "changed again");
    w.update();
    EXPECT_EQ(log.text(), "game: icons/K??cher.png cannot be used, names of files may only have a-z, A-Z, 0-9, _ - and .\n");
}

TEST(Files, SeesChangedNewAndDeletedFiles) {
    World w;
    w.write("game/a.txt", "one");
    w.write("game/b.txt", "one");
    w.mod("bob", "a.txt", "bob");
    w.start();
    EXPECT_EQ(w.update(), Names{});
    w.write("game/b.txt", "two");
    w.write("game/icons/new.png", "new");
    EXPECT_EQ(w.update(), (Names{"b.txt", "icons/new.png"}));
    EXPECT_EQ(World::text("b.txt") + World::text("icons/new.png"), "twonew");

    // Two changes in one moment have the same time.
    const auto time = std::filesystem::last_write_time(w.dir / "game/b.txt");
    w.write("game/b.txt", "three");
    std::filesystem::last_write_time(w.dir / "game/b.txt", time);
    EXPECT_EQ(w.update(), Names{"b.txt"});
    EXPECT_EQ(World::text("b.txt"), "three");

    // Nobody sees a change that lies below another layer, but whoever uses the lower files too has to know.
    w.write("game/a.txt", "two");
    EXPECT_EQ(w.update(), Names{"a.txt"});
    EXPECT_EQ(World::text("a.txt"), "bob");
    w.remove("user/mods/bob/a.txt");
    EXPECT_EQ(w.update(), Names{"a.txt"});
    EXPECT_EQ(World::text("a.txt"), "two");

    std::filesystem::rename(w.dir / "game/icons", w.dir / "game/pictures");
    EXPECT_EQ(w.update(), (Names{"icons/new.png", "pictures/new.png"}));
    w.remove("game/pictures/new.png");
    EXPECT_EQ(w.update(), Names{"pictures/new.png"});
    EXPECT_FALSE(Files::i().has("pictures/new.png"));
    EXPECT_EQ(w.update(), Names{});
}

/// Programs write a file in several steps, and some delete it first. Until two looks see the same, everything stays as it was.
TEST(Files, NeverSeesHalfAFile) {
    World w;
    w.write("game/x.txt", "one");
    w.write("game/y.txt", "one");
    w.start();
    std::string content;
    for (int i = 0; i < 5; ++i) {
        content += "more and more";
        w.write("game/x.txt", content);
        EXPECT_EQ(World::look(), Names{});
    }
    w.remove("game/y.txt");
    EXPECT_EQ(World::look(), Names{});
    w.write("game/y.txt", "two");
    EXPECT_EQ(World::look(), Names{"x.txt"});
    EXPECT_EQ(World::text("x.txt"), content);
    EXPECT_TRUE(Files::i().has("y.txt")) << "It was only gone for one look";
    EXPECT_EQ(w.update(), Names{"y.txt"});
    EXPECT_EQ(World::text("y.txt"), "two");
}

/// A player gets a newer version of a mod while the author of it plays.
TEST(Files, SeesAnotherZipFile) {
    World w;
    const auto mod = [](const std::string& version, const std::string& file) {
        return Zip{{{.name = "Bob/mod.txt", .content = "id = bob\nversion = " + version + "\n"},
                    {.name = "Bob/bob.txt", .content = "text of " + version},
                    {.name = file, .content = file}}}
            .bytes;
    };
    w.write("user/mods/bob.zip", mod("1.0", "Bob/bob_old.txt"));
    w.start();
    EXPECT_EQ(World::text("bob.txt"), "text of 1.0");
    const auto newer = mod("1.1", "Bob/bob_new.txt");
    w.write("user/mods/bob.zip", newer.substr(0, newer.size() / 2));
    EXPECT_EQ(w.update(), Names{}) << "Somebody still copies it";
    w.write("user/mods/bob.zip", newer);
    EXPECT_EQ(w.update(), (Names{"bob.txt", "bob_new.txt", "bob_old.txt", "mod.txt"}));
    EXPECT_EQ(World::text("bob.txt") + World::text("bob_new.txt"), "text of 1.1Bob/bob_new.txt");
    EXPECT_FALSE(Files::i().has("bob_old.txt"));
    EXPECT_EQ(w.problems(), "");
}

/// Until the new list counts, nobody can read a file that has only moved. So whoever has tried it has to hear of it.
TEST(Files, SeesFilesThatHaveMovedInAZipFile) {
    World w;
    const auto zip = [](usize size) {
        return Zip{{{.name = "mod.txt", .content = "id = bob\n"}, {.name = "bob_a.txt", .content = std::string(size, 'a')}, {.name = "bob_b.txt"}}}.bytes;
    };
    w.write("user/mods/bob.zip", zip(10));
    w.start();
    w.write("user/mods/bob.zip", zip(20'000));
    EXPECT_EQ(World::text("bob_b.txt"), "nothing");
    EXPECT_EQ(w.update(), (Names{"bob_a.txt", "bob_b.txt"}));
}

/// A modder packs his mod again, in a way that MLE cannot read. The log says so once, and not with every look.
TEST(Files, AZipFileThatCannotBeUsedAnyMore) {
    World w;
    const Zip zip{{{.name = "mod.txt", .content = "id = bob\n"}, {.name = "bob.txt", .content = "text"}}};
    w.write("user/mods/bob.zip", zip.bytes);
    w.start();
    const Log log;
    w.write("user/mods/bob.zip", Zip{zip}.set(zip.entries[1] + Zip::METHOD, u16{14}).bytes);
    EXPECT_EQ(w.update(), Names{});
    EXPECT_EQ(w.update(), Names{});
    EXPECT_EQ(log.text(), "mods/bob: bob.txt is encrypted or packed in a rare way, make a normal zip file\n");
    EXPECT_TRUE(Files::i().has("bob.txt"));
    w.write("user/mods/bob.zip", zip.bytes);
    EXPECT_EQ(w.update(), Names{});
    EXPECT_EQ(Files::i().problems(), Names{});
}

/// Some editors make a copy next to a file while they save it: bow.lua~
TEST(Files, AWrongNameThatIsOnlyThereForAMoment) {
    World w;
    w.write("game/bow.lua", "return 1\n");
    w.start();
    const Log log;
    w.write("game/bow.lua~", "return 1\n");
    std::ignore = World::look();
    w.remove("game/bow.lua~");
    EXPECT_EQ(w.update(), Names{});
    EXPECT_EQ(log.text(), "");
}

/// In a release nobody looks at the disk, until somebody who makes a mod wants it.
TEST(Files, LooksOnlyWhereSomebodyWorks) {
    World w;  // It is not started, because then this program would be one that somebody develops.
    w.write("game/sounds/select.wav", "one");
    w.mod("bob", "icons/bob.png", "one");
    const ServiceScope<Jobs> jobs;
    const ServiceScope<Files> files{
        std::vector<Files::Layer>{{.name = "game", .path = w.dir / "game"}, {.name = "mods/bob", .path = w.dir / "user/mods/bob", .watched = true}}};
    const auto look_twice = [] {
        std::ignore = World::look();
        std::ignore = World::look();
        return World::look();
    };
    w.write("game/sounds/select.wav", "changed");
    w.mod("bob", "icons/bob.png", "changed");
    EXPECT_EQ(look_twice(), Names{});
    EXPECT_EQ(Console::i().run("files.live_reload 1"), Result::OK);
    EXPECT_EQ(look_twice(), Names{"icons/bob.png"});
    EXPECT_EQ(World::text("icons/bob.png"), "changed");
    EXPECT_EQ(World::text("sounds/select.wav"), "changed") << "The disk is always read";
    EXPECT_EQ(Console::i().run("files.live_reload 0"), Result::OK);
    w.mod("bob", "icons/bob.png", "changed again");
    EXPECT_EQ(look_twice(), Names{});
}

TEST(Files, TheConsoleShowsWhereTheyAreFrom) {
    World w;
    w.write("game/weapons/cinder_bow.lua", "Data.weapon.cinder_bow = {}\n");
    w.write("game/weapons/cinder_bow.glb", "a");
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\n");
    w.mod("carl_ice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 13\n");
    w.mod("carl_ice", "weapons/cinder_bow.glb", "b");
    w.start();
    const auto run = [](std::string_view command) {
        const Log log;
        EXPECT_EQ(Console::i().run(command), Result::OK);
        return log.text();
    };
    EXPECT_EQ(run("files cinder_bow"),
              "mods/carl_ice/weapons/cinder_bow.glb instead of weapons/cinder_bow.glb\n"
              "weapons/cinder_bow.lua\n"
              "mods/carl_ice/weapons/cinder_bow.patch.lua and mods/bob_frost/weapons/cinder_bow.patch.lua\n");
    EXPECT_EQ(run("files mods/bob"),
              "mods/carl_ice/mod.txt and mods/bob_frost/mod.txt\nmods/carl_ice/weapons/cinder_bow.patch.lua and mods/bob_frost/weapons/cinder_bow.patch.lua\n");
    EXPECT_EQ(run("files cindr"), "there is no file \"cindr\"\n");
    EXPECT_EQ(run("files Cinder_Bow.lua"), "there is no file \"Cinder_Bow.lua\", did you mean \"weapons/cinder_bow.lua\"?\n");
    EXPECT_TRUE(run("files").contains("mle/colors.lua\n"));
}

TEST(Files, SaysWhatIsThereAtTheStart) {
    World w;
    const auto log_file = [&] { return readFileString(w.dir / "user/logs/latest.log").value_or(""); };
    w.write("game/x.txt", "x");
    w.start();
    EXPECT_TRUE(log_file().contains("[main] Mods: none\n"));
    w.mod("bob", "x.txt", "bob");
    w.mod("carl", "carl.lua", "return 1\n");
    w.write("user/mods/dora/mod.txt", "id = dora\nneeds = emil\n");
    w.start();
    const auto log = log_file();
    EXPECT_TRUE(log.contains("[main] Mods: bob 1.0, carl 1.0\n")) << log;
    EXPECT_TRUE(log.contains("[main] The mod dora is not used: it needs emil, which is not there\n")) << log;
    EXPECT_TRUE(std::regex_search(log, std::regex{"\\[main\\] Files: [0-9]+ in 5 layers, after [0-9]+\\.[0-9] ms\n"})) << log;
}

#ifndef _WIN32
/// Every system says it in its own words.
TEST(Files, SaysWhatTheSystemSays) {
    World w;
    w.start();
    w.write("long.txt", std::string(100, 'x'));
    const Log log;
    EXPECT_FALSE(readFileBytes(w.dir / "game").has_value());
    EXPECT_FALSE(readFileBytes(w.dir / "gone.txt").has_value());
    EXPECT_FALSE(OpenFile::open(w.dir / "gone.txt").has_value());
    auto file = OpenFile::open(w.dir / "long.txt").value();
    std::filesystem::resize_file(w.dir / "long.txt", 10);
    Bytes some(100);
    EXPECT_FALSE(file.read(0, some).has_value());
    EXPECT_EQ(w.shortened(log.text()),
              "Not a file but a folder: game\n"
              "Failed to open file: gone.txt: No such file or directory\n"
              "Failed to open file: gone.txt: No such file or directory\n"
              "Failed to read 100 bytes at 0 of a file with 100\n");
#ifdef __linux__
    const Log other;
    EXPECT_FALSE(readFileBytes("/proc/self/mem").has_value());  // Opens, but cannot be read
    EXPECT_EQ(other.text(), "Failed to read file: /proc/self/mem: Input/output error\n");
#endif
}

/// A slow disk may hold up the one who reads, but nobody else. Reading from a pipe takes until somebody has written into it.
TEST(Files, NobodyWaitsForAnotherOne) {
    World w;
    w.write("game/slow.txt", "a file");
    w.write("game/other.txt", "one");
    w.start();
    const auto pipe = w.dir / "game/slow.txt";
    std::filesystem::remove(pipe);
    ASSERT_EQ(mkfifo(pipe.c_str(), 0600), 0);

    std::string slow;
    std::thread reader{[&] { slow = World::text("slow.txt"); }};
    int fd = -1;
    while (fd < 0) {
        fd = open(pipe.c_str(), O_WRONLY | O_NONBLOCK);  // Fails until the other thread has opened it.
        std::this_thread::yield();
    }
    w.write("game/other.txt", "two");
    EXPECT_EQ(w.update(), (Names{"other.txt", "slow.txt"})) << "A pipe is no file";
    EXPECT_EQ(World::text("other.txt"), "two");
    EXPECT_EQ(write(fd, "content", 7), 7);
    close(fd);
    reader.join();
    EXPECT_EQ(slow, "content");
}
#endif
