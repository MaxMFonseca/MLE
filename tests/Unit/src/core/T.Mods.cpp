#include <algorithm>
#include <iterator>

#include "TestUtils.h"
#include "World.h"
#include "Zip.h"

namespace {
/// All mods with their problems. Those that are off have a - in front of them.
std::string list() {
    std::string ret;
    for (const auto& mod : Mods::i().all()) {
        ret += fmt::format("{}{}{}\n", mod.on ? "" : "-", mod.id, mod.problem.empty() ? "" : ": " + mod.problem);
    }
    return ret;
}
}  // namespace

TEST(Mods, AreFoldersAndZipFiles) {
    World w;
    const auto zip = [](const std::string& folder, const std::string& id) {
        return Zip{{{.name = folder + "mod.txt", .content = "id = " + id + "\n"}, {.name = folder + id + ".txt", .content = id}}};
    };
    w.write("user/mods/1/mod.txt", "id = folder\n");
    w.write("user/mods/1/folder.txt", "folder");
    w.write("user/mods/2/unpacked/mod.txt", "id = folder_in_folder\n");
    w.write("user/mods/3.zip", zip("", "zip").bytes);
    w.write("user/mods/4.ZIP", zip("Folder with a name that no file may have/", "folder_in_zip").bytes);
    w.write("user/mods/5/a.zip", zip("", "zip_in_folder").bytes);
    w.write("user/mods/6.zip", Zip{{{.name = "zip_in_zip.zip", .content = zip("", "zip_in_zip").bytes, .is_packed = false}}}.bytes);
    w.write("user/mods/7/8/9/mod.txt", "id = too_deep\n");
    w.write("user/mods/bow.png", "a picture");
    w.write("user/mods/empty/readme.txt", "no mod");
    w.write("user/mods/broken_1.zip", "no zip file");
    w.write("user/mods/broken_2.zip", Zip{zip("", "broken")}.set(zip("", "broken").entries[0] + Zip::SUM, 7U).bytes);
    w.write("user/mods/.DS_Store", "not ours");
    w.write("user/mods/.trash/mod.txt", "id = trash\n");
    w.start();
    EXPECT_EQ(list(), "folder\nfolder_in_folder\nzip\nfolder_in_zip\nzip_in_folder\n");
    EXPECT_EQ(World::text("folder.txt") + World::text("zip.txt") + World::text("folder_in_zip.txt") + World::text("zip_in_folder.txt"),
              "folderzipfolder_in_zipzip_in_folder");
    EXPECT_EQ(w.problems(),
              "user/mods/6.zip is not used: there is no mod.txt in it\n"
              "user/mods/7 is no mod. A mod is a folder or a zip file with a mod.txt in it. There is only a \"8/9/mod.txt\"\n"
              "user/mods/bow.png is no mod. A mod is a folder or a zip file with a mod.txt in it\n"
              "user/mods/broken_1.zip is not used: this is no zip file, or only a part of one\n"
              "user/mods/broken_2.zip is not used: its mod.txt is broken\n"
              "user/mods/empty is no mod. A mod is a folder or a zip file with a mod.txt in it\n");
}

TEST(Mods, SayWhatTheyAre) {
    World w;
    w.write("user/mods/a/mod.txt",
            "\xEF\xBB\xBF# My first mod\r\n\r\nid = bob_frost\r\nname = Frost Weapons\r\nversion=1.2\r\nauthor = B\u00F6b\r\n"
            "about = A bow of ice, and = signs\r\ngame = 1.4\r\nneeds = alice_bows 2.0, lib_ice\r\nafter = carl_ui,dora\r\n");
    w.write("user/mods/b/mod.txt", "id = short");
    w.start();
    ASSERT_EQ(Mods::i().all().size(), 2U);
    const auto& mod = Mods::i().all()[0];
    EXPECT_EQ(mod.id, "bob_frost");
    EXPECT_EQ(mod.name, "Frost Weapons");
    EXPECT_EQ(mod.version, "1.2");
    EXPECT_EQ(mod.author, "B\u00F6b");
    EXPECT_EQ(mod.about, "A bow of ice, and = signs");
    EXPECT_EQ(mod.game, "1.4");
    EXPECT_EQ(mod.needs, (std::map<std::string, std::string>{{"alice_bows", "2.0"}, {"lib_ice", "0"}}));
    EXPECT_EQ(mod.after, (std::vector<std::string>{"carl_ui", "dora"}));
    EXPECT_EQ(mod.path, w.dir / "user/mods/a");
    EXPECT_EQ(Mods::i().all()[1].name, "short");
}

TEST(Mods, MistakesInModTxt) {
    const std::vector<std::pair<std::string, std::string>> cases{
        {"", "mod.txt needs a line like \"id = bob_frost\", with letters from a to z, digits and _"},
        {"name = Bob\n", "mod.txt needs a line like \"id = bob_frost\", with letters from a to z, digits and _"},
        {"id = Bob's Mod\n", "mod.txt needs a line like \"id = bob_frost\", with letters from a to z, digits and _"},
        {"id = Bob\n", "mod.txt needs a line like \"id = bob_frost\", with letters from a to z, digits and _"},
        {"id = ../bob\n", "mod.txt needs a line like \"id = bob_frost\", with letters from a to z, digits and _"},
        {"id = bob\nfrost weapons\n", "mod.txt:2: expected a line like \"name = ...\", got \"frost weapons\""},
        {"id = bob\nnedes = a\n", "mod.txt:2: expected a line like \"needs = ...\", got \"nedes\""},
        {"id = bob\n\n# all\nneeds = Alice Bows >= 2\n", "mod.txt:4: expected a line like \"needs = alice_bows 2.0, bob_frost\", got \"Alice Bows >= 2\""},
        {"id = bob\nafter = alice bows dora\n", "mod.txt:2: expected a line like \"needs = alice_bows 2.0, bob_frost\", got \"alice bows dora\""},
        {"id = bob\nneeds = alice 2.0b\n", "mod.txt:2: expected a line like \"needs = alice_bows 2.0, bob_frost\", got \"alice 2.0b\""},
        {"id = bob\nversion = 1.2b\n", "mod.txt: a version has only numbers and dots, like 1.2"},
        {"id = bob\nversion = 1.2.3.4.5\n", "mod.txt: a version has only numbers and dots, like 1.2"},
        {"id = bob\nversion = -1\n", "mod.txt: a version has only numbers and dots, like 1.2"},
    };
    for (const auto& [text, message] : cases) {
        World w;
        w.write("user/mods/bob/mod.txt", text);
        w.start();
        EXPECT_EQ(w.problems(), fmt::format("user/mods/bob is not used: {}\n", message)) << text;
        EXPECT_TRUE(Mods::i().all().empty());
    }
}

TEST(Mods, WithTheSameId) {
    World w;
    w.mod_folders = {w.dir / "workshop", w.dir / "nowhere"};
    w.write("user/mods/old/mod.txt", "id = lib_ice\nversion = 1.9\n");
    w.write("user/mods/z_new/mod.txt", "id = lib_ice\nversion = 1.10\n");
    w.write("user/mods/same/mod.txt", "id = lib_ice\nversion = 1.10.0\n");
    w.write("user/mods/bob_frost/mod.txt", "id = bob_frost\nversion = 1.0\n");
    w.write("workshop/123/mod.txt", "id = bob_frost\nversion = 2.0\n");
    w.write("workshop/456/mod.txt", "id = carl_ice\n");
    w.start();
    EXPECT_EQ(w.problems(),
              "The mod lib_ice is there twice: user/mods/same is used, user/mods/old is not\n"
              "The mod lib_ice is there twice: user/mods/same is used, user/mods/z_new is not\n"
              "The mod bob_frost is there twice: user/mods/bob_frost is used, workshop/123 is not\n");
    EXPECT_EQ(Mods::i().used(), "bob_frost 1.0, lib_ice 1.10.0, carl_ice") << "Whoever works on a mod sees his own copy";
}

TEST(Mods, LieAboveTheOnesTheyName) {
    World w;
    w.write("user/mods/a/mod.txt", "id = a\nneeds = c 1.5\n");
    w.write("user/mods/b/mod.txt", "id = b\nafter = d, nobody\n");
    w.write("user/mods/c/mod.txt", "id = c\nversion = 1.10\n");
    w.write("user/mods/d/mod.txt", "id = d\n");
    w.start();
    EXPECT_EQ(Mods::i().used(), "c 1.10, a, d, b");
    EXPECT_TRUE(std::ranges::all_of(Mods::i().all(), &Mod::is_new));

    // The player's list decides about everything else.
    Mods::i().move("d", 0);
    EXPECT_EQ(list(), "d\nc\na\nb\n");
    EXPECT_FALSE(std::ranges::any_of(Mods::i().all(), &Mod::is_new)) << "The list knows all of them now";
    Mods::i().move("a", 0);
    EXPECT_EQ(list(), "d\nc\na\nb\n") << "a needs c";
    Mods::i().move("d", 99);
    EXPECT_EQ(list(), "c\na\nd\nb\n");
    Mods::i().move("nobody", 0);
    Mods::i().setOn("nobody", false);
    EXPECT_FALSE(Mods::i().needsRestart()) << "Everything is as it was at the start";
    Mods::i().move("d", 0);
    EXPECT_TRUE(Mods::i().needsRestart());
    EXPECT_EQ(Mods::i().used(), "c 1.10, a, d, b") << "It only counts from the next start on";
    w.start();
    EXPECT_EQ(Mods::i().used(), "d, c 1.10, a, b");
    EXPECT_EQ(w.problems(), "");
}

TEST(Mods, InACircleKeepTheOrderOfThePlayer) {
    World w;
    w.write("user/mods/a/mod.txt", "id = a\nneeds = b\n");
    w.write("user/mods/b/mod.txt", "id = b\nafter = c\n");
    w.write("user/mods/c/mod.txt", "id = c\nneeds = a\n");
    w.write("user/mods/d/mod.txt", "id = d\nneeds = d\n");
    w.start();
    EXPECT_EQ(Mods::i().used(), "d, a, c, b");
    EXPECT_EQ(w.problems(), "The mods a, b, c want to lie above each other, so the list of the player decides\n");

    // Then what a mod needs may come later in the list.
    w.write("user/mods/b/mod.txt", "id = b\nneeds = c\n");
    w.write("user/mods/c/mod.txt", "id = c\nneeds = a, nobody\n");
    w.start();
    EXPECT_EQ(list(), "d\na: it needs b, which cannot run itself\nc: it needs nobody, which is not there\nb: it needs c, which cannot run itself\n");
    EXPECT_EQ(Mods::i().used(), "d");
}

TEST(Mods, OutsideOfACircleLieAboveWhatTheyNeed) {
    World w;
    w.write("user/mods/a/mod.txt", "id = a\nneeds = b\n");
    w.write("user/mods/b/mod.txt", "id = b\nafter = c\n");
    w.write("user/mods/c/mod.txt", "id = c\nafter = b\n");
    w.start();
    EXPECT_EQ(Mods::i().used(), "b, a, c") << "a only waits for the circle of b and c";
}

TEST(Mods, DoNotRunWithoutWhatTheyNeed) {
    World w;
    w.write("user/mods/0/mod.txt", "id = lib_ice\nversion = 1.4\n");
    w.write("user/mods/a/mod.txt", "id = a\nneeds = lib_ice\n");
    w.write("user/mods/b/mod.txt", "id = b\nneeds = lib_ice 2.0\n");
    w.write("user/mods/c/mod.txt", "id = c\nneeds = nobody\n");
    w.write("user/mods/d/mod.txt", "id = d\nneeds = c\n");
    w.start();
    EXPECT_EQ(list(),
              "lib_ice\na\nb: it needs lib_ice 2.0, but 1.4 is there\nc: it needs nobody, which is not there\nd: it needs c, which cannot run itself\n");
    EXPECT_EQ(Mods::i().used(), "lib_ice 1.4, a");
    Mods::i().setOn("lib_ice", false);
    EXPECT_EQ(list(),
              "-lib_ice\na: it needs lib_ice, which is off\nb: it needs lib_ice, which is off\nc: it needs nobody, which is not there\nd: it needs c, which "
              "cannot run itself\n");
    EXPECT_TRUE(Mods::i().needsRestart());
    Mods::i().setOn("lib_ice", true);
    EXPECT_FALSE(Mods::i().needsRestart());

    w.write("user/mods/0/mod.txt", "id = lib_ice\n");
    w.start();
    EXPECT_EQ(Mods::i().all()[2].problem, "it needs lib_ice 2.0, but one without a version is there");
    w.write("user/mods/0/mod.txt", "id = lib_ice\nversion = 2\n");
    w.start();
    EXPECT_EQ(Mods::i().used(), "lib_ice 2, a, b");
}

/// It may only be on another disk today. So it keeps its place in the list.
TEST(Mods, ThatAreGoneComeBack) {
    World w;
    for (const std::string id : {"a", "b", "c"}) {
        w.write("user/mods/" + id + "/mod.txt", "id = " + id + "\n");
    }
    w.start();
    Mods::i().move("c", 0);
    std::filesystem::rename(w.dir / "user/mods/a", w.dir / "user/a");
    w.start();
    EXPECT_EQ(list(), "c\na: it is not there\nb\n");
    EXPECT_EQ(Mods::i().used(), "c, b");
    Mods::i().setOn("b", false);
    std::filesystem::rename(w.dir / "user/a", w.dir / "user/mods/a");
    w.write("user/mods/0/mod.txt", "id = new_one\n");
    w.start();
    EXPECT_EQ(list(), "c\na\n-b\nnew_one\n");
    EXPECT_EQ(Mods::i().used(), "c, a, new_one");
    EXPECT_EQ(std::ranges::count_if(Mods::i().all(), &Mod::is_new), 1);
    EXPECT_EQ(Mods::i().list_.get(), "c a -b");
}

/// Whoever unpacks an update next to the old version gets the new one.
TEST(Mods, TheHigherVersionInAFolderOfItsOwn) {
    World w;
    w.write("user/mods/bob_1.0/bob/mod.txt", "id = bob\nversion = 1.0\n");
    w.write("user/mods/bob_2.0/bob/mod.txt", "id = bob\nversion = 2.0\n");
    w.write("user/mods/carl.zip", Zip{{{.name = "mod.txt", .content = "id = carl\nversion = 1.0\n"}}}.bytes);
    w.write("user/mods/carl_new/carl/mod.txt", "id = carl\nversion = 1.1\n");
    w.start();
    EXPECT_EQ(Mods::i().used(), "bob 2.0, carl 1.1");
}

TEST(Mods, WithTheirModTxtInAnotherPlace) {
    World w;
    w.write("user/mods/1/Mod.txt", "id = a\n");
    w.write("user/mods/2/mod.txt.txt", "id = b\n");  // Windows shows it as mod.txt.
    w.write("user/mods/3.zip", Zip{{{.name = "Carl/mod.txt", .content = "id = carl\n"}, {.name = "readme.txt"}}}.bytes);
    w.write("user/mods/__MACOSX/4/._mod.txt", "from a Mac");
    w.start();
    EXPECT_EQ(w.problems(),
              "user/mods/1 is no mod. A mod is a folder or a zip file with a mod.txt in it. There is only a \"Mod.txt\"\n"
              "user/mods/2 is no mod. A mod is a folder or a zip file with a mod.txt in it. There is only a \"mod.txt.txt\"\n"
              "user/mods/3.zip is not used: there is no mod.txt in it. There is only a \"Carl/mod.txt\"\n");
}

/// A small zip file may have gigabytes of anything under this name. It is read before a player can switch the mod off.
TEST(Mods, WithAModTxtThatIsTooLarge) {
    World w;
    const auto text = "id = bob\nabout = " + std::string(100'000, 'x') + "\n";
    w.write("user/mods/bob.zip", Zip{{{.name = "mod.txt", .content = text}}}.bytes);
    w.write("user/mods/bob/mod.txt", text);
    w.start();
    EXPECT_EQ(w.problems(), "user/mods/bob is not used: its mod.txt is broken\nuser/mods/bob.zip is not used: its mod.txt is broken\n");
}

/// Most mistakes of beginners are a wrong folder, a wrong name or wrong capital letters.
TEST(Mods, NamesOfNewFiles) {
    World w;
    w.write("game/textures/logo.png", "game");
    w.write("game/textures/other.png", "game");
    w.write("game/mle/colour.patch.lua", "a mistake of the game");
    w.write("game/textures/new.png", "The game does not need a rule for new files");
    // These are fine.
    w.mod("bob", "textures/logo.png", "");
    w.mod("bob", "textures/bob.png", "");
    w.mod("bob", "textures/bob_new.png", "");
    w.mod("bob", "textures/bob/new.png", "");
    w.mod("bob", "bob/new.png", "");
    w.mod("bob", "bob.lua", "return 1\n");
    w.mod("bob", "readme.txt", "");
    w.mod("bob", "LICENSE", "");
    w.mod("bob", "preview.png", "");
    w.mod("bob", "textures/source.blend", "");
    w.mod("bob", ".git/config", "");
    w.mod("bob", "cook.lua", "return {}\n");
    w.mod("bob", "textures/logo.png.lua", "return {}\n");  // Settings for his logo.png
    w.mod("bob", "shared/0123456789abcdef.cooked", "");
    w.start();
    const std::string of_game = "game/mle/colour.patch.lua: there is no file \"mle/colour.lua\", did you mean \"mle/colors.lua\"?\n";
    EXPECT_EQ(w.problems(), of_game);

    w.mod("bob", "textures/Other.png", "");
    w.mod("bob", "textures/othr.png", "");
    w.mod("bob", "textures/bobby.png", "");
    w.mod("bob", "gone/x.png", "");
    w.mod("bob", "texture/bob_x.png", "");
    w.mod("bob", "nowhere/bob_x.png", "");
    w.mod("bob", "x.lua", "return 1\n");
    w.mod("bob", "textures/colors.patch.lua", "");
    w.mod("carl", "textures/lgo.png.lua", "return {}\n");
    w.mod("anna", "Textures/logo.png", "");  // Not bob, because on Windows this is his folder textures.
    w.start();
    EXPECT_EQ(w.problems(), of_game +
                                "mods/anna/Textures/logo.png: there is no file \"Textures/logo.png\", did you mean \"textures/logo.png\"? A new file "
                                "needs the id of the mod in its name, like Textures/anna_logo.png\n"
                                "mods/bob/x.lua: there is no file \"x.lua\". A new file needs the id of the mod in its name, like bob_x.lua\n"
                                "mods/bob/gone/x.png: there is no file \"gone/x.png\". A new file needs the id of the mod in its name, like gone/bob_x.png\n"
                                "mods/bob/nowhere/bob_x.png: the game has no folder \"nowhere\"\n"
                                "mods/bob/texture/bob_x.png: the game has no folder \"texture\", did you mean \"textures\"?\n"
                                "mods/bob/textures/Other.png: there is no file \"textures/Other.png\", did you mean \"textures/other.png\"? A new file needs "
                                "the id of the mod in its name, like textures/bob_Other.png (and 3 more like this in the same folder)\n"
                                "mods/carl/textures/lgo.png.lua: there is no file \"textures/lgo.png\", did you mean \"textures/logo.png\"?\n");
}

/// The editor of Windows adds a .txt that nobody sees, and many programs write .PNG.
TEST(Mods, NewFilesWithTheWrongEndingOrFolder) {
    World w;
    w.write("game/icons/gold.png", "game");
    w.write("game/icons/license.txt", "Everybody may use them");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
    w.mod("bob", "icons/gold.PNG", "");
    w.mod("bob", "weapons/bob_x.LUA", "");
    w.mod("bob", "weapons/readme.TXT", "");
    w.mod("carl", "weapons/bow.patch.lua.txt", "");
    w.mod("carl", "game/weapons/carl_x.lua", "return 1\n");  // Copied from a release with the folder around it
    w.start();
    EXPECT_EQ(w.problems(),
              "mods/bob/icons/gold.PNG: the ending has to be \".png\", not \".PNG\"\n"
              "mods/bob/weapons/bob_x.LUA: the ending has to be \".lua\", not \".LUA\"\n"
              "mods/carl/game/weapons/carl_x.lua: the game has no folder \"game\", did you mean \"weapons/carl_x.lua\"?\n"
              "mods/carl/weapons/bow.patch.lua.txt: the ending has to be \".lua\", not \".txt\"\n");
}

/// When two have a file with this name, the one of the game is meant.
TEST(Mods, DoNotMisleadEachOther) {
    World w;
    w.write("game/icons/gold.png", "game");
    w.mod("anna", "res/icons/gold.png", "");
    w.mod("bob", "textures/gold.png", "");
    w.start();
    EXPECT_TRUE(w.problems().contains("no file \"textures/gold.png\", did you mean \"icons/gold.png\"?")) << w.problems();
}

TEST(Mods, WithFilesOfTheSameName) {
    World w;
    w.write("game/icons/x.png", "game");
    w.mod("a", "icons/x.png", "a");
    w.mod("a", "icons/a_new.png", "a");
    w.mod("b", "icons/x.png", "b");
    w.mod("b", "icons/a_new.png", "b");
    for (const auto* line : {"after = a\n", "needs = a\n"}) {
        w.write("user/mods/b/mod.txt", fmt::format("id = b\n{}", line));
        w.start();
        EXPECT_EQ(World::text("icons/x.png") + World::text("icons/a_new.png"), "bb");
        EXPECT_EQ(w.problems(), "") << "b knows a, so it wants to replace its files";
    }
    w.mod("c", "icons/x.png", "c");
    w.start();
    EXPECT_EQ(World::text("icons/x.png"), "c");
    EXPECT_EQ(w.problems(),
              "mods/a/icons/x.png is not used, because mods/c/icons/x.png lies above it\n"
              "mods/b/icons/x.png is not used, because mods/c/icons/x.png lies above it\n");
}

/// A new version of the game may have changed what a mod replaces. For pictures that does not matter, and patches notice it themselves.
TEST(Mods, ForAnotherVersionOfTheGame) {
    World w;
    w.write("game/ui/Minimap.lua", "return { size = 100 }\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
    w.write("game/icons/gold.png", "gold");
    w.write("user/mods/bob/mod.txt", "id = bob\ngame = 1.3\n");
    w.mod("bob", "ui/Minimap.lua", "return { size = 50 }\n");
    w.mod("bob", "ui/bob_help.lua", "return {}\n");
    w.mod("bob", "weapons/bow.patch.lua", "Data.weapon.bow.damage = 1\n");
    w.mod("bob", "icons/gold.png", "gold of bob");
    const auto problems = [&](const std::string& version, const std::string& mod_txt) {
        w.version = version;
        w.write("user/mods/bob/mod.txt", mod_txt);
        w.start();
        return w.problems();
    };
    EXPECT_EQ(problems("1.4", "id = bob\ngame = 1.3\n"), "mods/bob/ui/Minimap.lua replaces a file and was made for version 1.3 of the game, but this is 1.4\n");
    EXPECT_EQ(World::text("ui/Minimap.lua"), "return { size = 50 }\n") << "It runs in any case";
    EXPECT_EQ(problems("1.4", "id = bob\ngame = 1.4.0\n"), "");
    EXPECT_EQ(problems("1.4", "id = bob\n"), "");
    EXPECT_EQ(problems("", "id = bob\ngame = 1.3\n"), "");
}

/// A game may read files with these names from every mod. Then they are no new files, and none of them replaces another.
TEST(Mods, WithAFileThatEveryModMayHave) {
    World w;
    w.mod("bob", "control.lua", "");
    w.start();
    EXPECT_EQ(w.problems(), "mods/bob/control.lua: there is no file \"control.lua\". A new file needs the id of the mod in its name, like bob_control.lua\n");
    w.mod_files = {"data.lua", "control.lua"};
    w.start();
    EXPECT_EQ(w.problems(), "");
    w.mod("bob", "control.lua", "return 1\n");
    w.update();
    EXPECT_EQ(w.problems(), "") << "Nor when it changes while the game runs";
}

TEST(Mods, WithTheSameFileThatEveryModMayHave) {
    World w;
    w.write("game/data.lua", "");
    w.mod("a", "data.lua", "");
    w.mod("b", "data.lua", "");
    w.start();
    EXPECT_EQ(w.problems(), "mods/a/data.lua is not used, because mods/b/data.lua lies above it\n");
    w.mod_files = {"data.lua"};
    w.start();
    EXPECT_EQ(w.problems(), "");
}

TEST(Mods, ForAnotherVersionWithAFileThatEveryModMayHave) {
    World w;
    w.write("game/data.lua", "");
    w.write("user/mods/bob/mod.txt", "id = bob\ngame = 1.3\n");
    w.mod("bob", "data.lua", "");
    w.start();
    EXPECT_EQ(w.problems(), "mods/bob/data.lua replaces a file and was made for version 1.3 of the game, but this is 1.4\n");
    w.mod_files = {"data.lua"};
    w.start();
    EXPECT_EQ(w.problems(), "");
}

/// Only exactly these names count, and only in the root of the mod.
TEST(Mods, WithNearlyAFileThatEveryModMayHave) {
    for (const std::string name : {"contol.lua", "Control.lua", "weapons/control.lua", "bow.lua"}) {
        World w;
        w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
        w.mod("bob", name, "");
        w.start();
        const auto problems = w.problems();
        EXPECT_TRUE(problems.contains(fmt::format("there is no file \"{}\"", name))) << problems;
        w.mod_files = {"control.lua"};
        w.start();
        EXPECT_EQ(w.problems(), problems);
    }
}

/// bob changes alice when she is there, and does not need her.
TEST(Mods, FilesForAModThatIsNotThere) {
    World w;
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
    w.write("game/icons/bow.png", "bow");
    w.write("user/mods/bob/mod.txt", "id = bob\nafter = alice\n");
    w.mod("bob", "weapons/alice_bow.patch.lua", "");
    w.mod("bob", "weapons/alise_bow.patch.lua", "");
    w.mod("bob", "icons/alice_bow.png", "");
    w.start();
    const std::string problem = "mods/bob/weapons/alise_bow.patch.lua: there is no file \"weapons/alise_bow.lua\"";
    EXPECT_EQ(w.problems(), problem + "\n");
    w.mod("alice", "weapons/alice_bow.lua", "Data.weapon.alice_bow = {}\n");
    w.mod("alice", "icons/alice_bow.png", "");
    w.start();
    EXPECT_EQ(w.problems(), problem + ", did you mean \"weapons/alice_bow.lua\"?\n");
}

TEST(Mods, FilesThatChangeWhileTheGameRuns) {
    World w;
    w.write("game/ui/Hud.lua", "return {}\n");
    w.mod("bob", "ui/Hud.patch.lua", "");
    w.start();
    EXPECT_EQ(w.problems(), "");
    w.remove("game/ui/Hud.lua");
    for (int i = 0; i < 3; ++i) {
        w.mod("bob", "ui/New.lua", "return {}\n");
        w.mod("bob", "ui/Hud.patch.lua", "");
        w.update();
        EXPECT_EQ(w.problems(), "mods/bob/ui/Hud.patch.lua: there is no file \"ui/Hud.lua\" (and 1 more like this in the same folder)\n");
    }
}

namespace {
/// A game where everybody can see whether the mod runs
struct GameWithMod : World {
    GameWithMod() {
        write("game/x.lua", "return \"game\"\n");
        mod("bob", "x.lua", "return \"mod\"\n");
    }
    [[nodiscard]] std::string whoRuns() const { return eval("require(\"x\")"); }
};
constexpr std::string_view SAFE_START = "The last start with mods has not worked, so they are off now";
}  // namespace

TEST(Mods, AreOffAfterAStartThatHasNotWorked) {
    GameWithMod w;
    const auto marker = w.dir / "user/running_mod.txt";
    w.start();
    EXPECT_EQ(w.whoRuns(), "\"mod\"");
    ASSERT_TRUE(std::filesystem::exists(marker));
    const auto content = readFileString(marker).value();
    w.stop();
    EXPECT_FALSE(std::filesystem::exists(marker)) << "A normal end";

    w.write("user/running_mod.txt", content);  // As if the program was gone in the middle of it
    w.start();
    EXPECT_EQ(w.whoRuns(), "\"game\"");
    EXPECT_EQ(Mods::i().safeStart(), fmt::format("{}. The last file that ran was mods/bob/x.lua", SAFE_START));
    EXPECT_FALSE(std::filesystem::exists(marker));
    w.start();
    EXPECT_EQ(w.whoRuns(), "\"game\"") << "It stays until the player decides";
    EXPECT_EQ(Mods::i().safeStart(), "");
    Mods::i().setOn("bob", true);
    EXPECT_TRUE(Mods::i().needsRestart());
    w.start();
    EXPECT_EQ(w.whoRuns(), "\"mod\"");
}

/// The start without mods may not work either, and then nobody saves the settings at the end.
TEST(Mods, StayOffWhenTheNextStartDoesNotWork) {
    GameWithMod w;
    w.write("user/running_mod.txt", "");
    w.start();
    EXPECT_EQ(Mods::i().used(), "");
    const auto settings = readFileString(w.dir / "user/settings.cfg").value_or("");
    w.stop();
    w.write("user/settings.cfg", settings);  // As they were while the program ran
    w.start();
    EXPECT_EQ(Mods::i().used(), "");
    EXPECT_EQ(Mods::i().safeStart(), "");
    EXPECT_EQ(list(), "bob: all mods are off\n");
    Mods::i().setOn("bob", true);
    EXPECT_EQ(list(), "bob\n");
}

TEST(Mods, AreOffForOneStart) {
    GameWithMod w;
    w.start({"--mods.enabled", "0"});
    EXPECT_EQ(w.whoRuns(), "\"game\"");
    EXPECT_EQ(Mods::i().used(), "");
    w.start();
    EXPECT_EQ(w.whoRuns(), "\"mod\"");
}

/// A broken picture can end the program too.
TEST(Mods, WithoutLuaCanStopAStartToo) {
    World w;
    const auto marker = w.dir / "user/running_mod.txt";
    w.write("game/x.png", "game");
    w.start();
    EXPECT_FALSE(std::filesystem::exists(marker));
    w.mod("bob", "x.png", "bob");
    w.start();
    ASSERT_TRUE(std::filesystem::exists(marker));
    Mods::i().startHasWorked();
    EXPECT_FALSE(std::filesystem::exists(marker));
    Mods::i().setRunning("mods/bob/late.lua");
    EXPECT_FALSE(std::filesystem::exists(marker));
    w.stop();
    w.write("user/running_mod.txt", "");
    w.start();
    EXPECT_EQ(Mods::i().safeStart(), SAFE_START);
    EXPECT_EQ(World::text("x.png"), "game");
}

TEST(ModsDeathTest, AreInTheCrashReport) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
    w.mod("bob", "weapons/bob_bow.lua", "Data.weapon.bob_bow = {}\n");
    w.mod("carl", "carl/carl.png", "picture");
    const auto crash = [&] {
        w.start();
        std::ignore = w.lua->require("data");
        MLE_CRASH("gone");
    };
    EXPECT_DEATH(crash(), "Crash report");

    const auto files = getEntriesInDirectory(w.dir / "user/crash");
    ASSERT_TRUE(files.has_value() && !files->empty());
    auto report = readFileString(files->back()).value();
    std::erase(report, '\r');  // Windows
    for (const auto* line : {"\nVersion: 1.4\n", "\nMods: bob 1.0, carl 1.0\n", "\nLast file of a mod: mods/bob/weapons/bob_bow.lua\n"}) {
        EXPECT_TRUE(report.contains(line)) << line << report;
    }
    // And the next start is one without mods.
    w.start();
    EXPECT_EQ(Mods::i().used(), "");
    EXPECT_EQ(Mods::i().safeStart(), fmt::format("{}. The last file that ran was mods/bob/weapons/bob_bow.lua", SAFE_START));
}
