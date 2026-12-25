#include <algorithm>

#include "SmallGame.h"
#include "mle/utils/Stopwatch.h"

/// What files write into Data, how mods change it, and what happens when somebody makes a mistake.

TEST(Data, IsReadIntoStructs) {
    SmallGame w;
    w.start();
    const auto data = w.data();
    EXPECT_EQ(w.errors(), "");
    ASSERT_EQ(data.weapons.size(), 1U);
    const auto& bow = data.weapons.at("cinder_bow");
    EXPECT_EQ(bow.display_name, "Cinder Bow");
    const auto path = bow.model.value_or(Model{}).path;
    EXPECT_EQ(path.file(), "weapons/bows.glb");
    EXPECT_EQ(path.part(), "cinder_bow");
    EXPECT_EQ(bow.skills, std::vector<std::string>{"fireball"});
    EXPECT_EQ(data.skills.size(), 2U);
    EXPECT_EQ(data.entities.size(), 3U);
    EXPECT_EQ(data.biomes.at("forest").wave_table[1].enemies[1].weight, 2);
}

TEST(Data, ManyModsChangeTheSameThing) {
    SmallGame w;
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\n");
    w.mod("carl_ice", "weapons/cinder_bow.patch.lua", "local bow = Data.weapon.cinder_bow\nbow.model.scale = bow.model.scale * 2\n");
    w.mod("dora", "data.patch.lua", "for _, entity in pairs(Data.entity) do\n\tif entity.enemy then\n\t\tentity.hp = entity.hp * 2\n\tend\nend\n");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(data.weapons.at("cinder_bow").damage, 12);
    EXPECT_EQ(data.weapons.at("cinder_bow").model.value_or(Model{}).scale, 2);
    EXPECT_EQ(data.entities.at("goblin").hp, 14);

    std::string history;
    for (const auto& [path, changes] : w.lua->history("data", {"entity.goblin.hp", "weapon.cinder_bow.damage", "weapon.cinder_bow.model", "weapon.club"})) {
        history += path + "\n";
        for (const auto& change : changes) {
            history += fmt::format("  {}: {}\n", change.file, change.text);
        }
    }
    EXPECT_EQ(history,
              "entity.goblin.hp\n"
              "  enemies/skitters.lua: 7\n"
              "  mods/dora/data.patch.lua: 14\n"
              "weapon.cinder_bow.damage\n"
              "  weapons/cinder_bow.lua: 10\n"
              "  mods/bob_frost/weapons/cinder_bow.patch.lua: 12\n"
              "weapon.cinder_bow.model\n"
              "  weapons/cinder_bow.lua: { path = \"weapons/bows.glb#cinder_bow\", scale = 1 }\n"
              "  mods/carl_ice/weapons/cinder_bow.patch.lua: { path = \"weapons/bows.glb#cinder_bow\", scale = 2 }\n"
              "weapon.club\n");
    EXPECT_EQ(w.data().entities.at("goblin").hp, 14) << "Nobody notices when files run again for the history";
    EXPECT_EQ(w.errors() + w.problems(), "");
}

/// Files run again for it, but what is wrong in there is known already.
TEST(Data, AHistoryHasNoMessages) {
    SmallGame w;
    w.write("game/weapons/club.lua", "Data.weapon.club = { display_name = \"Club\", color = Color(\"no color\") }\n");
    w.start();
    std::ignore = w.lua->require("data");
    EXPECT_TRUE(w.errors().starts_with("weapons/club.lua:1: expected a color")) << w.errors();
    w.lua->clearErrors();
    EXPECT_EQ(w.lua->history("data", {"weapon.club.display_name"})["weapon.club.display_name"].size(), 1U);
    EXPECT_EQ(w.errors(), "");
}

TEST(Data, TheOrderOfChanges) {
    SmallGame w;
    w.mod("alice", "data.patch.lua", "for _, entity in pairs(Data.entity) do\n\tentity.hp = (entity.hp or 1) * 2\nend\n");
    w.mod("alice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\n");
    w.mod("bob", "enemies/skitters.patch.lua", "Data.entity.goblin.hp = 100\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = Data.weapon.cinder_bow.damage * 2\n");
    w.start();
    EXPECT_EQ(w.data().entities.at("goblin").hp, 200) << "Files of single things come first";
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 24);
    w.mod("bob", "weapons/cinder_bow.lua", "Data.weapon.cinder_bow = { display_name = \"Bob\", damage = 1 }\n");
    w.remove("user/mods/bob/weapons/cinder_bow.patch.lua");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 12) << "A patch changes the highest file, also from a lower layer";
    EXPECT_EQ(w.data().weapons.at("cinder_bow").display_name, "Bob");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Data, WhoMayWriteWhat) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\", \"enemies\")\n");
    w.write("game/lib/goblins.lua", "return function(name, hp) Data.entity[name] = { hp = hp } end\n");
    w.write("game/enemies/goblins.lua", "local make_goblin = require(\"lib/goblins\")\nmake_goblin(\"goblin\", 7)\nmake_goblin(\"goblin_viking\", 80)\n");
    w.write("game/enemies/a.lua", "Data.weapon.sword = { damage = 1 }\n");
    w.write("game/weapons/z.lua", "Data.weapon.sword = { damage = 2 }\n");
    w.write("game/weapons/two.lua", "local shared = { fire = 1 }\nData.weapon.club = { damages = shared }\nData.weapon.axe = { damages = shared }\n");
    w.write("game/weapons/1-9.glb.lua", "this belongs to 1-9.glb");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { damage = 5 }\n");
    w.mod("bob", "weapons/two.patch.lua", "Data.weapon.club.damages.fire = 50\nData.weapon.bob_axe = { damage = 9 }\n");
    w.mod("bob", "weapons/bob_a.lua", "Data.weapon.sword = { damage = 3 }\n");
    w.mod("alice", "weapons/bow.lua", "Data.weapon.bow = { damage = 6 }\n");
    w.mod("bob", "weapons/bow.patch.lua", "Data.weapon.bow.damage = Data.weapon.bow.damage * 2\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"enemies/goblins\").entity"), "{ goblin = { hp = 7 }, goblin_viking = { hp = 80 } }")
        << "A function of another module writes into the Data of the file that calls it";
    EXPECT_EQ(w.eval("require(\"data\").weapon"), R"lua({
    axe = { damages = { fire = 1 } },
    bob_axe = { damage = 9 },
    bow = { damage = 12 },
    club = { damages = { fire = 50 } },
    sword = { damage = 2 },
})lua");
    // First the folders in the order of the call, then the mods.
    EXPECT_EQ(w.errors(),
              "enemies/a.lua:1: Data.weapon.sword is there already, from weapons/z.lua. To change it, write weapons/z.patch.lua\n"
              "mods/bob/weapons/bob_a.lua:1: Data.weapon.sword is there already, from weapons/z.lua. To change it, write weapons/z.patch.lua\n");
}

/// What several things need may lie next to them.
TEST(Data, AFolderMayHaveOtherModules) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/a_numbers.lua", "return { damage = 5 }\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { damage = require(\"weapons/a_numbers\").damage }\n");
    w.write("game/weapons/for_cpp.lua", "return { 1 }\n");
    w.start();
    EXPECT_TRUE(w.lua->require("weapons/for_cpp").has_value());
    EXPECT_EQ(w.eval("require_all(\"weapons\")"), "{ weapon = { bow = { damage = 5 } } }") << "In the console";
    EXPECT_EQ(w.eval("require(\"data\")"), "{ weapon = { bow = { damage = 5 } } }");
    EXPECT_EQ(w.errors(), "");
}

TEST(Data, FoldersMayBeAskedForTwice) {
    World w;
    w.write("game/data.lua", "local data = require_all(\"weapons\", \"weapons/bows\")\ndata.enemy = require_all(\"enemies\").enemy\nreturn data\n");
    w.write("game/weapons/bows/bow.lua", "Data.weapon.bow = 5\n");
    w.write("game/enemies/bat.lua", "Data.enemy.bat = 3\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"data\")"), "{ enemy = { bat = 3 }, weapon = { bow = 5 } }");
    w.write("game/weapons/club.lua", "Data.weapon.club = 4\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"data\")"), "{ enemy = { bat = 3 }, weapon = { bow = 5, club = 4 } }") << "Both calls count";
    EXPECT_EQ(w.errors(), "");
}

TEST(Data, WrongValuesOfModsCostNothing) {
    SmallGame w;
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = \"12\"\nData.weapon.cinder_bow.model.path = \"weapons/bow.glb\"\n");
    w.mod("carl_ice", "weapons/cinder_bow.patch.lua",
          "Data.weapon.cinder_bow.damage = -1\nData.weapon.cinder_bow.display_name = nil\nData.weapon.cinder_bow.dammage = 5\n");
    w.mod("dora", "game/biomes/forest.patch.lua", "Data.biome.forest.wave_table[2].enemies[2].weight = {}\n");
    w.mod("emil", "game/biomes/forest.patch.lua", "table.insert(Data.biome.forest.wave_table[1].enemies, { name = \"goblin\", weight = 7 })\n");
    w.mod("fritz", "enemies/skitters.patch.lua", "Data.entity.thorn_skitter = nil\n");
    w.mod("gina", "enemies/skitters.patch.lua", "Data.entity.goblin.speed = 50\n");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(w.errors(),
              "mods/bob_frost/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/carl_ice/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/dora/game/biomes/forest.patch.lua is not used because of these mistakes\n"
              "mods/gina/enemies/skitters.patch.lua is not used because of these mistakes\n"
              "game/biomes/forest.lua:5: biome.forest.wave_table[2].enemies[1].name: there is no entity.thorn_skitter any more, because of "
              "mods/fritz/enemies/skitters.patch.lua\n"
              "mods/dora/game/biomes/forest.patch.lua:1: biome.forest.wave_table[2].enemies[2].weight: expected a number, got a table\n"
              "mods/gina/enemies/skitters.patch.lua:1: entity.goblin.speed: has to be smaller than hp\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number, got \"12\"\n"
              "mods/carl_ice/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -1\n"
              "mods/carl_ice/weapons/cinder_bow.patch.lua:3: weapon.cinder_bow.dammage: nothing reads this key, did you mean \"damage\"?\n"
              "mods/carl_ice/weapons/cinder_bow.patch.lua:2: weapon.cinder_bow.display_name: this key has to be there\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua:2: weapon.cinder_bow.model.path: there is no file \"weapons/bow.glb\", did you mean "
              "\"weapons/bows.glb\"?\n");
    EXPECT_EQ(data.weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(data.weapons.at("cinder_bow").display_name, "Cinder Bow");
    EXPECT_EQ(data.weapons.at("cinder_bow").model.value_or(Model{}).path.text, "weapons/bows.glb#cinder_bow");
    EXPECT_EQ(data.entities.size(), 2U);
    EXPECT_EQ(data.entities.at("goblin").speed, 1);
    ASSERT_EQ(data.biomes.at("forest").wave_table[0].enemies.size(), 2U);
    EXPECT_EQ(data.biomes.at("forest").wave_table[0].enemies[1].weight, 7);
    ASSERT_EQ(data.biomes.at("forest").wave_table[1].enemies.size(), 1U);
    EXPECT_EQ(data.biomes.at("forest").wave_table[1].enemies[0].weight, 2);
}

/// The mistake is found at a key that this mod has not touched.
TEST(Data, ValuesThatDoNotFitTogether) {
    SmallGame w;
    w.mod("bob", "enemies/skitters.patch.lua", "Data.entity.thorn_skitter.hp = 1\n");
    w.start();
    EXPECT_EQ(w.data().entities.at("thorn_skitter").hp, 5);
    EXPECT_EQ(w.errors(),
              "mods/bob/enemies/skitters.patch.lua is not used because of these mistakes\n"
              "mods/bob/enemies/skitters.patch.lua: entity.thorn_skitter.speed: has to be smaller than hp\n");
}

TEST(Data, MissingKeys) {
    SmallGame w;
    w.write("game/weapons/club.lua", "Data.weapon.club = {\n\tdamage = 1,\n\tmodel = { scale = 2 },\n}\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "local bow = Data.weapon.cinder_bow\n\nbow.display_name = nil\n");
    w.mod("carl", "weapons/carl_bow.lua", "Data.weapon.carl_bow = { display_name = \"Bow\", damage = 2 }\n");
    w.mod("dora", "weapons/carl_bow.patch.lua", "Data.weapon.carl_bow.model = { scale = 2 }\n");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(data.weapons.size(), 2U);
    EXPECT_EQ(data.weapons.at("cinder_bow").display_name, "Cinder Bow");
    EXPECT_FALSE(data.weapons.at("carl_bow").model.has_value());
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/dora/weapons/carl_bow.patch.lua is not used because of these mistakes\n"
              "mods/dora/weapons/carl_bow.patch.lua:1: weapon.carl_bow.model.path: this key has to be there\n"
              "mods/bob/weapons/cinder_bow.patch.lua:3: weapon.cinder_bow.display_name: this key has to be there\n"
              "weapons/club.lua:1: weapon.club.display_name: this key has to be there\n"
              "weapons/club.lua:3: weapon.club.model.path: this key has to be there\n");
}

/// Alice has done nothing wrong when bob removes a thing that she uses. So the rest of her file has to stay.
TEST(Data, ThingsThatAreGone) {
    SmallGame w;
    w.mod("alice", "game/biomes/forest.patch.lua",
          "local enemies = Data.biome.forest.wave_table[1].enemies\ntable.insert(enemies, { name = \"thorn_skitter\", weight = 5 })\ntable.insert(enemies, { "
          "name = \"goblin\", weight = 6 })\n");
    w.mod("bob", "enemies/skitters.patch.lua", "Data.entity.thorn_skitter = nil\n");
    w.start();
    const auto data = w.data();
    ASSERT_EQ(data.biomes.at("forest").wave_table[0].enemies.size(), 2U);
    EXPECT_EQ(data.biomes.at("forest").wave_table[0].enemies[1].weight, 6);
    const std::string text = ": there is no entity.thorn_skitter any more, because of mods/bob/enemies/skitters.patch.lua\n";
    EXPECT_EQ(w.errors(), "mods/alice/game/biomes/forest.patch.lua: biome.forest.wave_table[1].enemies[2].name" + text +
                              "game/biomes/forest.lua:5: biome.forest.wave_table[2].enemies[1].name" + text);
}

TEST(Data, NamesThatWereNeverThere) {
    SmallGame w;
    w.write("game/weapons/x.lua", "Data.weapon.x = {\n\tdisplay_name = \"X\",\n\tskills = { \"ice\", \"firebal\" },\n}\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\nData.weapon.cinder_bow.skills = { \"poison\" }\n");
    w.start();
    const auto game = w.data();
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/bob/weapons/cinder_bow.patch.lua:2: weapon.cinder_bow.skills[1]: there is no skill \"poison\"\n"
              "weapons/x.lua:3: weapon.x.skills[2]: there is no skill \"firebal\", did you mean \"fireball\"?\n");
    EXPECT_EQ(game.weapons.at("x").skills, std::vector<std::string>{"ice"});
    EXPECT_EQ(game.weapons.at("cinder_bow").damage, 10) << "Nobody else is to blame, so the file of the mod does not count";
}

TEST(Data, AFileThatIsGoneSinceTheLastLook) {
    SmallGame w;
    w.start();
    w.remove("game/enemies/skitters.lua");
    EXPECT_TRUE(w.data().entities.empty());
    EXPECT_TRUE(w.errors().starts_with("enemies/skitters.lua cannot be read\n")) << w.errors();
}

/// Files that were copied from an old version of the game, renamed inside but not outside, or are meant to be added.
TEST(Data, AFileThatReplacesAnotherNeedsEverything) {
    SmallGame w;
    w.write("game/broken.lua", "return { a = 1, }}\n");
    w.mod("bob", "ui/Hud.lua", "local Hud = {}\nfunction Hud.title() return \"bob\" end\nreturn Hud\n");
    w.mod("bob", "ui/Menu.lua", "return { title = \"bob\" }\n");
    w.mod("bob", "data.lua", "Data.weapon.bob_bow = { display_name = \"Bow\" }\n");
    w.mod("bob", "weapons/cinder_bow.lua", "Data.weapon.bob_bow = { display_name = \"Bow\" }\n");
    w.mod("bob", "weapons/skills.lua", "return { fireball = {} }\n");
    w.mod("bob", "broken.lua", "return { a = 2 }\n");
    w.mod("carl", "weapons/cinder_bow.lua", "Data.weapon.cinder_bow = { display_name = \"Carl\" }\nData.weapon.carl_bow = { display_name = \"Bow\" }\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Hud\").title(1) .. require(\"ui/Menu\")(\"play\")[1].text .. require(\"broken\").a"), "\"game 1play2\"");
    const auto data = w.data();
    EXPECT_EQ(data.weapons.at("cinder_bow").display_name, "Carl");
    EXPECT_EQ(data.weapons.size(), 2U);
    EXPECT_EQ(data.skills.size(), 2U);
    EXPECT_EQ(w.errors(),
              "mods/bob/ui/Hud.lua needs everything that ui/Hud.lua has, but it has no boss. To change only a part, write ui/Hud.patch.lua\n"
              "mods/bob/ui/Menu.lua needs everything that ui/Menu.lua has, but it has no function. To change only a part, write ui/Menu.patch.lua\n"
              "mods/bob/weapons/skills.lua needs everything that weapons/skills.lua has, but it has no skill.fireball, skill.ice. To change only a part, write "
              "weapons/skills.patch.lua\n"
              "mods/bob/data.lua needs everything that data.lua has, but it has no biome, entity, skill. To change only a part, write data.patch.lua\n");
}

/// A forgotten "local" in one mod must not break all others.
TEST(Data, GlobalVariables) {
    SmallGame w;
    w.mod("bob", "weapons/bob_bow.lua", "Data = { weapon = { bob_bow = { display_name = \"x\" } } }\n");
    w.mod("carl", "weapons/carl_bow.lua", "string = \"bow\"\nData.weapon.carl_bow = { display_name = string }\n");
    w.mod("dora", "weapons/dora_bow.lua", "Data.weapon.dora_bow = { display_name = \"dora\", on_hit = function() hits = 1 end }\n");
    w.mod("emil", "weapons/emil_bow.lua", "Data.weapon.emil_bow = { display_name = \"emil\", on_hit = function() return healt end }\n");
    w.start();
    w.lua->setGlobal("health", 5);
    const auto data = w.data();
    EXPECT_EQ(data.weapons.size(), 3U);
    std::ignore = data.weapons.at("dora_bow").on_hit.call();
    std::ignore = data.weapons.at("emil_bow").on_hit.call();
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/bob_bow.lua:1: \"Data\" is not a local variable, and files cannot change global ones\n"
              "mods/carl/weapons/carl_bow.lua:1: \"string\" is not a local variable, and files cannot change global ones\n"
              "mods/dora/weapons/dora_bow.lua:1: \"hits\" is not a local variable, and files cannot change global ones\n"
              "mods/emil/weapons/emil_bow.lua:1: there is no global \"healt\", did you mean \"health\"?\n");
    EXPECT_EQ(w.eval("(\"x\"):rep(3) .. string.rep(\"y\", 2)"), "\"xxxyy\"");
    EXPECT_TRUE(w.lua->run("console = 5").has_value()) << "The console may do everything";
    EXPECT_EQ(w.eval("console"), "5");
}

TEST(Data, FilesWithMistakesDoNotCount) {
    SmallGame w;
    w.mod("bob_frost", "ui/Hud.lua", "local Hud = {}\nfunction Hud.title() return bob\" end\nreturn Hud\n");
    w.mod("carl_ice", "ui/Hud.patch.lua",
          "local Hud = require(\"ui/Hud\")\nlocal old = Hud.title\nfunction Hud.title(text) return \"carl \" .. old(text) end\n");
    w.mod("dora", "ui/Hud.patch.lua", "local Hud = require(\"ui/Hud\")\nHud.title = nil\nHud.x.y = 5\n");
    w.mod("dora", "weapons/cinder_bow.lua", "return { damage = 5 }\n");
    w.mod("dora", "weapons/dora.lua", "Data.weapon.cinder_bow = { damage = 5 }\nData.skill.dora = {}\n");
    w.mod("emil", "weapons/emil.lua", "Data.weapon.cinder_bow.damage = 5\n");
    w.mod("emil", "weapons/emil_2.lua", "Data.weapon = { }\n");
    w.mod("emil", "weapons/emil_3.lua", "function string.split() end\n");
    w.mod("fritz", "ui/Hud.lua", "local Hud = {}\nfunction Hud.title() return \"fritz\" end\n");  // Without a return
    w.mod("fritz", "weapons/bow.lua", "-- Data.weapon.cinder_bow = {}\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Hud\").title(1)"), "\"carl game 1\"");
    EXPECT_EQ(w.data().skills.size(), 3U);
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(w.errors(),
              "mods/fritz/ui/Hud.lua neither returns something nor writes into Data. Is the return at its end missing?\n"
              "mods/bob_frost/ui/Hud.lua:2: unfinished string near '\" end'\n"
              "mods/dora/ui/Hud.patch.lua:3: attempt to index field 'x' (a nil value) (it ran after mods/carl_ice/ui/Hud.patch.lua)\n"
              "mods/dora/weapons/cinder_bow.lua needs everything that weapons/cinder_bow.lua has, but it has no weapon.cinder_bow. To change only a part, "
              "write weapons/cinder_bow.patch.lua\n"
              "mods/emil/weapons/emil.lua:1: Data only has what this file writes, and that is no weapon.cinder_bow. To change one, write a .patch.lua\n"
              "mods/emil/weapons/emil_2.lua:1: expected a line like Data.weapon.my_weapon = { ... }\n"
              "mods/emil/weapons/emil_3.lua:1: string.split cannot be changed, because everybody uses it. Make a local function\n"
              "mods/fritz/weapons/bow.lua neither returns something nor writes into Data. Is the return at its end missing?\n"
              "mods/dora/weapons/dora.lua:1: Data.weapon.cinder_bow is there already, from weapons/cinder_bow.lua. To change it, write "
              "weapons/cinder_bow.patch.lua\n");
    EXPECT_EQ(w.problems(),
              "mods/bob_frost/ui/Hud.lua is not used, because mods/fritz/ui/Hud.lua lies above it\n"
              "mods/fritz/weapons/bow.lua: there is no file \"weapons/bow.lua\". A new file needs the id of the mod in its name, like weapons/fritz_bow.lua\n");

    w.mod("dora", "weapons/cinder_bow.lua", "Data.weapon.cinder_bow = { display_name = \"Bow of Dora\", damage = 5 }\n");
    w.update();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 5);
}

TEST(Data, EveryMistakeHasItsMessage) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/a_both.lua", "Data.weapon.both = {}\nreturn { 1 }\n");
    w.write("game/weapons/b_unused.lua", "return { 1 }\n");
    w.write("game/weapons/c_number.lua", "\nData.weapon[1] = {}\n");
    w.write("game/weapons/d_kind.lua", "Data.entity = {}\n");
    w.write("game/weapons/e_index.lua", "Data[1].x = {}\n");
    w.write("game/weapons/f_reads.lua", "local bow = Data.weapon.bow\n");
    w.write("game/weapons/g_module.lua", "local a = 1\nrequire(\"ui/Menu.lua\")\n");
    w.write("game/weapons/h_missing.lua", "local a = 1\nrequire(\"weapons/h_mising\")\n");
    w.write("game/weapons/i_late.lua", "Data.weapon.late = {\n\tnow = function() return Data end,\n}\n");
    w.write("game/weapons/j_folder.lua", "local a = require_all(\"weaponz\")\n");
    w.write("game/weapons/k_nothing.lua", "local a = 1\n");
    w.write("game/weapons/l_circle.lua", "require(\"weapons/m_circle\")\n");
    w.write("game/weapons/m_circle.lua", "require(\"weapons/l_circle\")\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"data\").weapon.late.now()"), "error");
    EXPECT_EQ(w.errors(),
              "weapons/a_both.lua: a file either writes into Data or returns something. Put what it returns into a file of its own\n"
              "weapons/c_number.lua:2: expected a line like Data.weapon.my_weapon = { ... }\n"
              "weapons/d_kind.lua:1: expected a line like Data.entity.my_entity = { ... }\n"
              "weapons/e_index.lua:1: expected a line like Data.weapon.my_weapon = { ... }\n"
              "weapons/f_reads.lua:1: Data only has what this file writes, and that is no weapon.bow. To change one, write a .patch.lua\n"
              "weapons/g_module.lua:2: \"ui/Menu.lua\" cannot be a module, their names look like \"ui/Menu\"\n"
              "weapons/h_missing.lua:2: there is no file \"weapons/h_mising.lua\", did you mean \"weapons/h_missing.lua\"?\n"
              "weapons/j_folder.lua:1: there are no Lua files in the folder \"weaponz\"\n"
              "weapons/k_nothing.lua neither returns something nor writes into Data. Is the return at its end missing?\n"
              "weapons/m_circle.lua:1: a module requires itself: weapons/l_circle.lua -> weapons/m_circle.lua -> weapons/l_circle.lua\n"
              "weapons/b_unused.lua writes nothing into Data, and nobody requires it. Expected a line like Data.weapon.bow = { ... }\n"
              "weapons/i_late.lua:2: Data is only there while a file is loading. Later it is require(\"data\")\n");
}

/// A script can do everything with tables, also what makes no sense.
TEST(Data, NoLongerLooksLikeData) {
    SmallGame w;
    w.write("game/weapons/a.lua", "rawset(Data, \"weapon\", 5)\n");
    w.write("game/weapons/b.lua", "Data.weapon.b = {}\nrawset(Data.weapon, 1, {})\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon = 5\n");
    w.mod("carl", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\n");
    w.mod("dora", "weapons/cinder_bow.patch.lua", "return 5\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 12);
    const std::string text = ": expected a line like Data.weapon.my_weapon = { ... }\n";
    EXPECT_EQ(w.errors(), "weapons/a.lua" + text + "weapons/b.lua" + text + "mods/bob/weapons/cinder_bow.patch.lua" + text +
                              "mods/dora/weapons/cinder_bow.patch.lua: expected a line like Data.weapon.my_weapon = { ... } " +
                              "(it ran after mods/carl/weapons/cinder_bow.patch.lua)\n");

    EXPECT_TRUE(w.lua->run("require(\"weapons/cinder_bow\").weapon = 5").has_value());
    w.write("game/weapons/skills.lua", "Data.skill.fireball = { attack_speed = 5 }\n");
    w.update();
    EXPECT_EQ(w.data().skills.at("fireball").attack_speed, 5);
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 12) << "It had a mistake, so it runs again with every reload";

    // This one has no mistake, so it stays as the script has left it.
    EXPECT_TRUE(w.lua->run("require(\"weapons/skills\").skill = 5").has_value());
    w.write("game/weapons/club.lua", "Data.weapon.club = { display_name = \"Club\" }\n");
    w.update();
    EXPECT_EQ(w.data().weapons.at("club").display_name, "Club");
    EXPECT_TRUE(w.errors().contains("weapons/skills.lua" + text)) << w.errors();
}

/// The value was written by a loop over everything, which is in a file of a mod.
TEST(Data, WhoIsToBlameForAValue) {
    SmallGame w;
    w.write("game/weapons/club.lua", "Data.weapon.club = {\n\tdisplay_name = \"Club\",\n\ticon = 5,\n\tdamage = 1001,\n}\n");
    w.mod("bob", "data.patch.lua", "for _, weapon in pairs(Data.weapon) do\n\tweapon.damage = weapon.damage .. \"\"\nend\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(w.errors(),
              "mods/bob/data.patch.lua is not used because of these mistakes\n"
              "mods/bob/data.patch.lua:2: weapon.cinder_bow.damage: expected a number, got \"10\"\n"
              "mods/bob/data.patch.lua:2: weapon.club.damage: expected a number, got \"1001\"\n"
              "weapons/club.lua:4: weapon.club.damage: expected a number from 0 to 1000, got 1001\n"
              "weapons/club.lua:3: weapon.club.icon: expected the name of a file, got 5\n");
}

/// Nothing that a file makes can take away what others have made, or take forever.
TEST(Data, StrangeTables) {
    SmallGame w;
    const auto is_there = [&] { return w.data().weapons.contains("cinder_bow"); };
    const std::string make_deep = "local t = {}\nfor i = 1, 10000 do t = { t } end\n";
    w.write("game/weapons/strange.lua", make_deep + "Data.weapon.strange = { display_name = \"Strange\", t = t }\n");
    w.start();
    EXPECT_TRUE(is_there());
    EXPECT_EQ(w.errors(), "weapons/strange.lua:3: weapon.strange.t: nothing reads this key\n");
    w.write("game/weapons/strange.lua",
            "local f = print\nfor i = 1, 10000 do local g = f f = function() g() end end\nData.weapon.strange = { display_name = \"Strange\", on_hit = f }\n");
    w.update();
    EXPECT_TRUE(is_there());
    EXPECT_EQ(w.errors(), "");
    w.write("game/weapons/strange.lua", "Data.weapon.strange = { display_name = \"Strange\" }\nData.weapon.strange.me = Data.weapon.strange\n");
    w.update();
    EXPECT_TRUE(is_there());
    EXPECT_EQ(w.errors(), "weapons/strange.lua:2: weapon.strange.me: nothing reads this key\n");
    w.write("game/weapons/strange.lua",
            "Data.weapon.strange = setmetatable({}, { __metatable = false, __index = { display_name = \"Strange\", damage = 5 } })\n");
    w.update();
    EXPECT_EQ(w.data().weapons.at("strange").damage, 5);
    EXPECT_EQ(w.errors(), "");

    w.write("game/weapons/strange.patch.lua", make_deep + "Data.weapon.strange.t = t\n");
    w.update();
    EXPECT_TRUE(is_there());
    EXPECT_EQ(w.errors(), "weapons/strange.patch.lua:3: weapon.strange.t: nothing reads this key\n");

    // Each one of these keys is a mistake, but there are only places for some of them.
    w.remove("game/weapons/strange.patch.lua");
    w.write("game/weapons/strange.lua", "Data.weapon.strange = { display_name = \"Strange\" }\nfor i = 1, 3000 do Data.weapon.strange[i] = { i } end\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = -1\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_TRUE(w.errors().contains("weapons/strange.lua:2: weapon.strange[1]: nothing reads this key\n")) << w.errors();
    EXPECT_TRUE(w.errors().contains("mods/bob/weapons/cinder_bow.patch.lua is not used because of these mistakes\n")) << w.errors();
}

/// Functions in things run long after all changes. So what they need from Data they take from there when they run.
TEST(Data, NumbersForFunctions) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/fire_staff.lua", R"lua(local muzzle = { x = 1 }
Data.skill.fireball = {
	attack_speed = 0.75,
	tuning = { damage = 5, speed = 16 },
	on_use = function(ctx)
		local tuning = require("data").skill.fireball.tuning
		return tuning.damage * ctx + muzzle.x
	end,
}
)lua");
    w.mod("bob", "weapons/fire_staff.patch.lua", "Data.skill.fireball.tuning.damage = 12\n");
    w.mod("carl", "data.patch.lua", "for _, skill in pairs(Data.skill) do\n\tif skill.tuning then skill.tuning.damage = skill.tuning.damage * 2 end\nend\n");
    w.start();
    const auto* const on_use = "require(\"data\").skill.fireball.on_use(10)";
    EXPECT_EQ(w.eval(on_use), "241");
    const auto table_r = w.lua->require("data");
    ASSERT_TRUE(table_r.has_value());
    EXPECT_EQ(lua::read<GameData>(*table_r).value_or(GameData{}).skills.at("fireball").on_use.call<f32>(10), 241.0F) << "C++ sees the same";
    w.mod("bob", "weapons/fire_staff.patch.lua", "Data.skill.fireball.tuning.damage = 10\n");
    w.update();
    EXPECT_EQ(w.eval(on_use), "201");
    EXPECT_EQ(w.errors() + w.problems(), "");

    // What a function has in a local variable is not in Data any more.
    w.write("game/lib/burn.lua",
            "local burn = { damage = 1 }\nreturn function(name)\n\tData.skill[name] = { burn = burn, on_use = function() return burn.damage end }\nend\n");
    w.write("game/weapons/fire_staff.lua", R"lua(local fireball = { attack_speed = 0.75, tuning = { damage = 5 } }
local tuning = fireball.tuning
local function explode() return 1 end
local function damage() return tuning.damage end
function fireball.on_use() return damage() end
function fireball.on_hit() return fireball.attack_speed end
fireball.explode = explode
Data.skill.fireball = fireball
Data.skill.comet = { tuning = tuning, on_use = function() return explode() end }
for _, name in ipairs({ "cold", "burning", "dust", "earth" }) do require("lib/burn")(name) end -- The first one in the alphabet is in the message.
)lua");
    w.update();
    EXPECT_EQ(w.errors(),
              "lib/burn.lua:3: this function does not see what others change in Data.skill.burning, because it uses the local \"burn\". Take it from "
              "require(\"data\").skill.burning\n"
              "weapons/fire_staff.lua:4: this function does not see what others change in Data.skill.comet, because it uses the local \"tuning\". Take it from "
              "require(\"data\").skill.comet\n"
              "weapons/fire_staff.lua:6: this function does not see what others change in Data.skill.fireball, because it uses the local \"fireball\". Take it "
              "from require(\"data\").skill.fireball\n"
              "weapons/fire_staff.lua:9: this function does not see what others change in Data.skill.fireball, because it uses the local \"explode\". Take it "
              "from require(\"data\").skill.fireball\n");
    EXPECT_EQ(w.eval("require(\"data\").skill.fireball.tuning.damage"), "20") << "The file counts, only its functions do not see it";
}

/// A whole file of a mod with a value that only C++ can judge. Then the one of the game counts again.
TEST(Data, AWrongValueInAFileThatReplacesAnother) {
    SmallGame w;
    w.mod("bob", "weapons/cinder_bow.lua", "Data.weapon.cinder_bow = {\n\tdisplay_name = \"Bob\",\n\tdamage = -5,\n}\n");
    w.mod("carl", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = Data.weapon.cinder_bow.damage + 1\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 11) << "The file of carl is right, he has only calculated with a wrong number";
    EXPECT_EQ(w.data().weapons.at("cinder_bow").display_name, "Cinder Bow");
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/cinder_bow.lua is not used because of these mistakes\n"
              "mods/bob/weapons/cinder_bow.lua:3: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -5\n");
    w.mod("bob", "weapons/cinder_bow.lua", "Data.weapon.cinder_bow = {\n\tdisplay_name = \"Bob\",\n\tdamage = 5,\n}\n");
    w.update();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 6);
    EXPECT_EQ(w.errors(), "");
}

/// Alice's own file is broken, and the one of bob that replaces it has a wrong value. So there is nothing better than what bob has written.
TEST(Data, AWrongValueWithoutAnotherFile) {
    SmallGame w;
    w.write("user/mods/bob/mod.txt", "id = bob\nafter = alice\n");
    w.mod("alice", "weapons/alice_bow.lua", "oops\n");
    w.mod("bob", "weapons/alice_bow.lua", "Data.weapon.alice_bow = { display_name = \"Bow\", damage = -5 }\n");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(data.weapons.at("alice_bow").display_name, "Bow");
    EXPECT_EQ(data.weapons.at("alice_bow").damage, 1) << "What C++ has without a value";
    EXPECT_EQ(w.errors(),
              "mods/alice/weapons/alice_bow.lua:2: '=' expected near '<eof>'\n"
              "mods/bob/weapons/alice_bow.lua:1: weapon.alice_bow.damage: expected a number from 0 to 1000, got -5\n");
    w.mod("alice", "weapons/alice_bow.lua", "Data.weapon.alice_bow = { display_name = \"Alice\" }\n");
    w.update();
    EXPECT_EQ(w.data().weapons.at("alice_bow").display_name, "Alice");
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/alice_bow.lua is not used because of these mistakes\n"
              "mods/bob/weapons/alice_bow.lua:1: weapon.alice_bow.damage: expected a number from 0 to 1000, got -5\n");
}

/// The game may replace files of the engine, which have the same name. Messages have to say whose file it is.
TEST(Data, AWrongValueInAFileInsteadOfOneOfTheEngine) {
    SmallGame w;
    w.write("engine/mle/bows/bow.lua", "Data.weapon.mle_bow = { display_name = \"Engine\", damage = 2 }\n");
    w.write("game/mle/bows/bow.lua", "\nData.weapon.mle_bow = { display_name = \"Game\", damage = -5 }\n");
    w.write("game/data.lua", "return require_all(\"weapons\", \"mle/bows\")\n");
    w.layers.insert(w.layers.begin(), {.name = "mle", .path = w.dir / "engine"});
    w.start();
    EXPECT_EQ(w.data().weapons.at("mle_bow").display_name, "Engine");
    EXPECT_EQ(w.errors(),
              "game/mle/bows/bow.lua is not used because of these mistakes\n"
              "game/mle/bows/bow.lua:2: weapon.mle_bow.damage: expected a number from 0 to 1000, got -5\n");
}

/// Whoever calculates with a wrong value of another mod has done nothing wrong, and neither has the next one.
TEST(Data, OneModDoesNotBreakAnother) {
    SmallGame w;
    const std::string loop = "for _, weapon in pairs(Data.weapon) do\n\tweapon.damage = weapon.damage ";
    w.mod("a_small", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = -5\n");
    w.mod("b_double", "data.patch.lua", loop + "* 2\nend\nData.entity.goblin.hp = 50\n");
    w.mod("c_more", "data.patch.lua", loop + "- 1\nend\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 19);
    EXPECT_EQ(w.data().entities.at("goblin").hp, 50);
    EXPECT_EQ(w.errors(),
              "mods/a_small/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/a_small/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -5\n");
    // Two of them are wrong on their own, with the right one between them.
    w.mod("c_more", "data.patch.lua", loop + "- 100\nend\n");
    w.update();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 20);
    EXPECT_EQ(w.errors(),
              "mods/a_small/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/c_more/data.patch.lua is not used because of these mistakes\n"
              "mods/a_small/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -5\n"
              "mods/c_more/data.patch.lua:2: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -80\n");
}

/// bob's bow needs the menu, the menu needs the data, and the data needs the bow. Only his file is left out, and the menu works later.
TEST(Data, AModMakesACircle) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/ui/Menu.lua", "local data = require(\"data\")\nreturn { title = \"bow \" .. data.weapon.bow.damage }\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { damage = 10 }\n");
    w.mod("bob", "weapons/bow.lua", "require(\"ui/Menu\")\nData.weapon.bow = { damage = 12 }\n");
    w.start();
    std::ignore = w.lua->require("data");
    std::ignore = w.lua->require("ui/Menu");
    const auto title = [&] { return w.eval("require(\"ui/Menu\").title"); };
    const std::string message = "ui/Menu.lua:1: a module requires itself: data.lua -> mods/bob/weapons/bow.lua -> ui/Menu.lua -> data.lua\n";
    EXPECT_EQ(title(), "\"bow 10\"");
    EXPECT_EQ(w.errors(), message);
    w.write("game/ui/Menu.lua", "local data = require(\"data\")\nreturn { title = \"Bow \" .. data.weapon.bow.damage }\n");
    w.update();
    EXPECT_EQ(w.loaded, (std::vector<std::string>{"weapons/bow.lua", "data.lua", "ui/Menu.lua"}));
    EXPECT_EQ(title(), "\"Bow 10\"");
    EXPECT_EQ(w.errors(), message);
    w.mod("bob", "weapons/bow.lua", "Data.weapon.bow = { damage = 12 }\n");
    w.update();
    EXPECT_EQ(title(), "\"Bow 12\"");
    EXPECT_EQ(w.errors(), "");
}

/// Bob fails already in Lua, because Alice has made a table of the number. Without her file his is right, so nothing is said about it.
TEST(Data, AMistakeThatIsGone) {
    SmallGame w;
    w.mod("alice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = { 5 }\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = Data.weapon.cinder_bow.damage * 2\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 20);
    EXPECT_EQ(w.errors(),
              "mods/alice/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/alice/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number, got a table\n");
}

/// The new version of the game wants another value, and all the old mods still write what was right before.
TEST(Data, ManyOldMods) {
    static int rounds = 0;
    struct CountedData {
        GameData data;
        void read(lua::TableReader& r) {
            ++rounds;
            data.read(r);
        }
    };
    constexpr int MODS = 15;
    SmallGame w;
    std::string expected;
    for (int i = 10; i < 10 + MODS; ++i) {
        const bool is_right = i % 3 == 0;
        w.mod(fmt::format("mod_{}", i), "weapons/cinder_bow.patch.lua",
              is_right ? "Data.weapon.cinder_bow.damage = Data.weapon.cinder_bow.damage + 1\n" : "Data.weapon.cinder_bow.damage = -100\n");
        expected += is_right ? "" : fmt::format("mods/mod_{}/weapons/cinder_bow.patch.lua is not used because of these mistakes\n", i);
    }
    w.start();
    const auto table_r = w.lua->require("data");
    ASSERT_TRUE(table_r.has_value());
    rounds = 0;
    const auto data_r = lua::read<CountedData>(*table_r);
    ASSERT_TRUE(data_r.has_value());
    EXPECT_EQ(data_r->data.weapons.at("cinder_bow").damage, 15);
    EXPECT_LE(rounds, 3 * MODS);
    std::string errors;
    for (const auto& error : w.lua->errors()) {
        errors += error.contains("is not used") ? error + '\n' : "";
    }
    EXPECT_EQ(errors, expected);
}

/// A mod with many mistakes must not hide the one of another mod, and the game keeps its own places too.
TEST(Data, EveryModHasItsOwnPlacesForMistakes) {
    SmallGame w;
    for (int i = 0; i < 30; ++i) {
        w.mod("alice", fmt::format("weapons/alice_{}.lua", i), "oops\n");
    }
    w.mod("bob", "weapons/bob_bow.lua", "Data.weapon.bob_bow = { display_name = 5 }\n");
    w.mod("carl", "data.patch.lua", "for i = 1, 300 do\n\tData.weapon[\"w\" .. i] = { display_name = i }\nend\n");
    w.write("game/weapons/club.lua", "oops\n");
    w.start();
    std::ignore = w.data();
    const auto count = [&](std::string_view start) {
        return std::ranges::count_if(w.lua->errors(), [&](const auto& error) { return error.starts_with(start); });
    };
    EXPECT_EQ(count("mods/alice/"), 16);
    EXPECT_EQ(count("mods/carl/"), 16);
    EXPECT_EQ(count("mods/carl/data.patch.lua is not used because of these mistakes"), 1);
    EXPECT_EQ(count("mods/bob/weapons/bob_bow.lua:1: weapon.bob_bow.display_name: expected a text, got 5"), 1);
    EXPECT_EQ(count("weapons/club.lua:"), 1);
}

/// Many files need one that is broken. That is one mistake.
TEST(Data, OneMistakeIsOneMessage) {
    SmallGame w;
    w.write("game/lib/ice.lua", "local M = {}\nM.cold = 1 +\nreturn M\n");
    for (int i = 0; i < 30; ++i) {
        w.write(fmt::format("game/weapons/ice_{}.lua", i),
                fmt::format("local ice = require(\"lib/ice\")\nData.weapon.ice_{} = {{ display_name = \"Ice\", damage = ice.cold }}\n", i));
    }
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = require(\"lib/ice\").cold\n");
    w.start();
    EXPECT_EQ(w.data().weapons.size(), 1U);
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(w.errors(), "lib/ice.lua:3: unexpected symbol near 'return'\n");
    w.write("game/lib/ice.lua", "local M = {}\nM.cold = 2\nreturn M\n");
    w.update();
    EXPECT_EQ(w.data().weapons.size(), 31U);
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 2);
    EXPECT_EQ(w.errors(), "");
}

/// The first message needs a line while data.lua is still running, and nobody knows its patches yet.
TEST(Data, EveryMessageHasItsLine) {
    SmallGame w;
    w.mod("alice", "weapons/alice_ice.lua", "\nData.skill.ice = {}\n");
    w.mod("bob", "data.patch.lua", "\n\nData.skill.ice.attack_speed = -1\n");
    w.start();
    std::ignore = w.data();
    EXPECT_EQ(w.errors(),
              "mods/alice/weapons/alice_ice.lua:2: Data.skill.ice is there already, from weapons/skills.lua. To change it, write weapons/skills.patch.lua\n"
              "mods/bob/data.patch.lua is not used because of these mistakes\n"
              "mods/bob/data.patch.lua:3: skill.ice.attack_speed: expected at least 0, got -1\n");
}

/// Alice's file does not count because of its wrong number. So it is also no longer true that the ice of the game is in the way.
TEST(Data, NoMessagesOfFilesThatDoNotCount) {
    SmallGame w;
    w.mod("alice", "weapons/cinder_bow.lua", "Data.weapon.cinder_bow = { display_name = \"Alice\", damage = -1 }\nData.skill.ice = {}\n");
    w.start();
    std::ignore = w.data();
    EXPECT_EQ(w.errors(),
              "mods/alice/weapons/cinder_bow.lua is not used because of these mistakes\n"
              "mods/alice/weapons/cinder_bow.lua:1: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -1\n");
}

/// Lua only keeps the last 60 letters of a name.
TEST(Data, MessagesHaveTheWholeName) {
    World w;
    const std::string folder = "a_folder_with_a_long_name/and_another_one_in_it/";
    w.mod("somebody_with_a_long_name", folder + "somebody_with_a_long_name_syntax.lua", "local x = = 5\n");
    w.mod("somebody_with_a_long_name", folder + "somebody_with_a_long_name_error.lua", "local x\nreturn x.y\n");
    w.mod("somebody_with_a_long_name", folder + "somebody_with_a_long_name_fine.lua", "return function()\n\terror(\"wrong\")\nend\n");
    w.start();
    const auto module = [&](const std::string& name) { return folder + "somebody_with_a_long_name_" + name; };
    const auto label = [&](const std::string& name) { return "mods/somebody_with_a_long_name/" + module(name) + ".lua"; };
    EXPECT_FALSE(w.lua->require(module("syntax")).has_value());
    EXPECT_FALSE(w.lua->require(module("error")).has_value());
    const auto fine_r = w.lua->require(module("fine"));
    ASSERT_TRUE(fine_r.has_value());
    const auto fn_r = lua::to<lua::Fn>(*fine_r);
    ASSERT_TRUE(fn_r.has_value());
    EXPECT_EQ(fn_r->where(), label("fine") + ":1");
    std::ignore = fn_r->call();
    EXPECT_EQ(w.errors(), label("syntax") + ":1: unexpected symbol near '='\n" + label("error") + ":2: attempt to index local 'x' (a nil value)\n" +
                              label("fine") + ":2: wrong\n");
}

/// The one of the small mod is above it and wrong. Without it, the large one is right.
TEST(Data, TwoMistakesOfOneModSwitchOffNobodyElse) {
    SmallGame w;
    w.mod("alice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = -5\nData.weapon.cinder_bow.display_name = 5\n");
    w.mod("bob", "data.patch.lua", "for _, weapon in pairs(Data.weapon) do\n\tweapon.damage = weapon.damage * 2\nend\nData.entity.goblin.hp = 70\n");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(data.weapons.at("cinder_bow").damage, 20);
    EXPECT_EQ(data.entities.at("goblin").hp, 70);
    EXPECT_EQ(w.errors(),
              "mods/alice/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/alice/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number from 0 to 1000, got -5\n"
              "mods/alice/weapons/cinder_bow.patch.lua:2: weapon.cinder_bow.display_name: expected a text, got 5\n");
}

/// carl changes later what bob has calculated with. So the file of bob would say something else when it runs again.
TEST(Data, WhoIsToBlameWhenALibraryHasChangedSince) {
    SmallGame w;
    w.write("game/lib/rules.lua", "return { damage = 10 }\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "local rules = require(\"lib/rules\")\nData.weapon.cinder_bow.damage = rules.damage * 200\n");
    w.mod("carl", "weapons/skills.patch.lua", "require(\"lib/rules\").damage = 4\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/bob/weapons/cinder_bow.patch.lua:2: weapon.cinder_bow.damage: expected a number from 0 to 1000, got 2000\n");
}

/// Many begin a patch like every other file: with a new table, and with a return at the end.
TEST(Data, APatchThatReturnsOnlyAPart) {
    SmallGame w;
    w.mod("bob", "ui/Hud.patch.lua", "local Hud = {}\nfunction Hud.title(text) return \"bob \" .. text end\nreturn Hud\n");
    w.mod("bob", "ui/Menu.patch.lua", "return { { text = \"mine\" } }\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "return { weapon = { club = {} } }\n");
    w.start();
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(w.eval("require(\"ui/Hud\").title(\"\") .. require(\"ui/Hud\").boss() .. require(\"ui/Menu\")(\"!\")[1].text"), "\"game boss!\"");
    const std::string needs = ".patch.lua: what it returns needs everything that was there, but it has no ";
    EXPECT_EQ(w.errors(), "mods/bob/weapons/cinder_bow" + needs + "weapon.cinder_bow. To change only a part, change Data and return nothing\n" +  //
                              "mods/bob/ui/Hud" + needs + "boss. To change only a part, change require(\"ui/Hud\") and return nothing\n" + "mods/bob/ui/Menu" +
                              needs + "function. To change only a part, change require(\"ui/Menu\") and return nothing\n");
}

TEST(Data, AThingMadeFromAnotherOne) {
    SmallGame w;
    w.mod("bob", "weapons/bob_bow.lua",
          "local bow = require(\"weapons/cinder_bow\").weapon.cinder_bow\nbow.damage = 30\nbow.model.scale = 2\nData.weapon.bob_bow = bow\n");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(data.weapons.at("bob_bow").damage, 30);
    EXPECT_EQ(data.weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(data.weapons.at("cinder_bow").model.value_or(Model{}).scale, 1);
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Data, SmallMistakesOfBeginners) {
    SmallGame w;
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.long_sword.damage = 12\n");
    w.mod("bob", "weapons/bob_a.lua", "local bow = data.weapon.cinder_bow\n");
    w.mod("bob", "weapons/bob_b.lua", "local function make() local ret = {} end\nData.weapon.bob_b = make()\n");
    w.mod("bob", "weapons/bob_c.lua", "Data.weapon.bob_c = {\n\t\"skills\": { \"ice\" },\n}\n");
    w.mod("bob", "mle/colors.lua", "return {}\n");
    w.start();
    const auto colors = w.errors();
    EXPECT_TRUE(colors.starts_with("mods/bob/mle/colors.lua needs everything that mle/colors.lua has, but it has no ") &&
                colors.ends_with(" more. To change only a part, write mle/colors.patch.lua\n") && std::ranges::count(colors, ',') == 9)
        << colors;
    w.lua->clearErrors();
    std::ignore = w.data();
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/cinder_bow.patch.lua:1: attempt to index field 'long_sword' (a nil value). Data only has what weapons/cinder_bow.lua writes "
              "here\n"
              "mods/bob/weapons/bob_a.lua:1: there is no global \"data\", did you mean \"Data\"?\n"
              "mods/bob/weapons/bob_b.lua:2: Data.weapon.bob_b is nil, so there is nothing to write\n"
              "mods/bob/weapons/bob_c.lua:2: '}' expected (to close '{' at line 1) near ':', it has to be a = in Lua\n");
}

/// Its files run several times until everybody who has a mistake is found.
TEST(Data, TheLogHasEveryMessageOnce) {
    SmallGame w;
    w.mod("anna", "weapons/anna_bow.lua", "nothing()\n");
    w.mod("bob", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = \"12\"\n");
    w.start();
    const Log log;
    std::ignore = w.data();
    const auto text = log.text();
    const std::string message = "mods/anna/weapons/anna_bow.lua:1: there is no global \"nothing\"\n";
    EXPECT_TRUE(text.contains(message)) << text;
    EXPECT_EQ(text.find(message), text.rfind(message)) << text;
}

TEST(Data, OneBrokenFileThatManyNeed) {
    SmallGame w;
    w.write("game/lib/ai.lua", "local ai = {}\n");  // The return is missing.
    for (const auto* name : {"a", "b", "c"}) {
        w.write(fmt::format("game/enemies/{}.lua", name), fmt::format("local ai = require(\"lib/ai\")\nData.entity.{} = {{}}\n", name));
    }
    w.start();
    std::ignore = w.data();
    EXPECT_EQ(w.errors(), "lib/ai.lua neither returns something nor writes into Data. Is the return at its end missing?\n");
}

TEST(Data, MistakesInDataLua) {
    SmallGame w;
    w.write("game/data.lua", "return require_all({ \"weapons\" })\n");
    w.start();
    EXPECT_FALSE(w.lua->require("data").has_value());
    EXPECT_EQ(w.errors(), "data.lua: require_all takes the names of folders, like require_all(\"weapons\", \"enemies\")\n");
    w.write("game/data.lua", "return require_all\n");
    w.start();
    std::ignore = w.data();
    EXPECT_EQ(w.errors(), "data.lua: expected a table, got a function\n");
}
