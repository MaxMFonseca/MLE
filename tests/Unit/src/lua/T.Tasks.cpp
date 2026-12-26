#include "SmallGame.h"
#include "Zip.h"

/// What somebody who makes a mod (M) or a game (D) wants to do, each with the few lines that it takes.
/// M15, making a mod in a shipped game, is Files.LooksOnlyWhereSomebodyWorks. D5, live reload, is T.LuaReload.cpp. D7, a release, is tests/Game.

TEST(Tasks, M1ReplaceFiles) {
    SmallGame w;
    w.mod("bob_frost", "icons/gold.png", "new gold");
    w.mod("bob_frost", "sounds/select.wav", "new sound");
    w.mod("bob_frost", "ui/Minimap.lua", "return { size = 200 }\n");
    w.start();
    EXPECT_EQ(World::text("icons/gold.png") + World::text("sounds/select.wav") + w.eval("require(\"ui/Minimap\").size"), "new goldnew sound200");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, M3AddAWeapon) {
    SmallGame w;
    w.mod("bob_frost", "weapons/bob_frost_bow.glb", "model");
    w.mod("bob_frost", "weapons/bob_frost_bow.png", "icon");
    w.mod("bob_frost", "weapons/bob_frost_bow_shot.wav", "shot");
    w.mod("bob_frost", "weapons/bob_frost_bow.lua", R"lua(Data.weapon.bob_frost_bow = {
	display_name = "Frost Bow",
	icon = "weapons/bob_frost_bow.png",
	model = { path = "weapons/bob_frost_bow.glb", scale = 1.0 },
	skills = { "bob_frost_bolt" },
}
Data.skill.bob_frost_bolt = {
	attack_speed = 0.9,
	audio = { cast = "weapons/bob_frost_bow_shot.wav" },
}
)lua");
    w.start();
    const auto data = w.data();
    EXPECT_EQ(data.weapons.at("bob_frost_bow").display_name, "Frost Bow");
    EXPECT_EQ(data.skills.at("bob_frost_bolt").audio.at("cast").text, "weapons/bob_frost_bow_shot.wav");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, M4AddAnEnemyToEveryWave) {
    SmallGame w;
    w.mod("bob_frost", "enemies/bob_frost_wolf.lua", "Data.entity.bob_frost_wolf = { hp = 20, enemy = true }\n");
    w.mod("bob_frost", "game/biomes/forest.patch.lua", R"lua(for _, wave in ipairs(Data.biome.forest.wave_table) do
	table.insert(wave.enemies, { name = "bob_frost_wolf", weight = 3, pack_min = 2, pack_max = 4 })
end
)lua");
    w.start();
    const auto waves = w.data().biomes.at("forest").wave_table;
    ASSERT_EQ(waves.size(), 2U);
    EXPECT_EQ(waves[0].enemies.size(), 2U);
    EXPECT_EQ(waves[1].enemies.size(), 3U);
    EXPECT_EQ(waves[1].enemies[2].name, "bob_frost_wolf");
    EXPECT_EQ(waves[1].enemies[2].pack_max, 4);
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, M5ChangeOneFunction) {
    SmallGame w;
    w.mod("bob_frost", "ui/Hud.patch.lua", R"lua(local Hud = require("ui/Hud")
local old = Hud.title
function Hud.title(text)
	return old(text) .. " (frost)"
end
)lua");
    w.mod("bob_frost", "ui/Minimap.patch.lua", "require(\"ui/Minimap\").size = 30\n");
    w.mod("bob_frost", "ui/Menu.patch.lua", R"lua(local menu = require("ui/Menu")
return function(text)
	local lines = menu(text)
	table.insert(lines, 1, { text = "Frost Weapons 1.2" })
	return lines
end
)lua");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Hud\").title(\"1\") .. require(\"ui/Hud\").boss()"), "\"game 1 (frost)boss\"");
    EXPECT_EQ(w.eval("require(\"ui/Minimap\").size"), "30");
    EXPECT_EQ(w.eval("require(\"ui/Menu\")(\"play\")[1].text .. require(\"ui/Menu\")(\"play\")[2].text"), "\"Frost Weapons 1.2play\"");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, M6ChangeAModThatMayBeMissing) {
    for (const bool alice : {false, true}) {
        SmallGame w;
        w.write("user/mods/bob_frost/mod.txt", "id = bob_frost\nafter = alice_bows\n");
        w.mod("bob_frost", "weapons/bob_frost_bolt.lua", "Data.skill.bob_frost_bolt = {}\n");
        w.mod("bob_frost", "weapons/alice_bows_long.patch.lua", "Data.weapon.alice_bows_long.skills = { \"bob_frost_bolt\" }\n");
        w.mod("bob_frost", "ui/bob_frost_help.lua",
              "local alice = try_require(\"weapons/alice_bows_long\")\nif alice then\n\treturn { \"with alice\" }\nend\nreturn { \"alone\" }\n");
        if (alice) {
            w.mod("alice_bows", "weapons/alice_bows_long.lua", "Data.weapon.alice_bows_long = { display_name = \"Long\", skills = { \"fireball\" } }\n");
        }
        w.start();
        const auto data = w.data();
        EXPECT_EQ(data.weapons.contains("alice_bows_long"), alice);
        if (alice) {
            EXPECT_EQ(data.weapons.at("alice_bows_long").skills, std::vector<std::string>{"bob_frost_bolt"});
        }
        EXPECT_EQ(w.eval("require(\"ui/bob_frost_help\")[1]"), alice ? "\"with alice\"" : "\"alone\"");
        EXPECT_EQ(w.errors() + w.problems(), "");
    }
}

TEST(Tasks, M9UseALibrary) {
    SmallGame w;
    w.write("user/mods/lib_ice/mod.txt", "id = lib_ice\nversion = 2.1\n");
    w.write("user/mods/lib_ice/lib_ice/ice.lua", "return { cold = function(n) return n * 2 end }\n");
    w.write("user/mods/bob_frost/mod.txt", "id = bob_frost\nneeds = lib_ice 2.0\n");
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = require(\"lib_ice/ice\").cold(21)\n");
    w.start();
    EXPECT_EQ(Mods::i().used(), "lib_ice 2.1, bob_frost");
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 42);
    EXPECT_EQ(w.errors() + w.problems(), "");
    w.write("user/mods/lib_ice/mod.txt", "id = lib_ice\nversion = 1.4\n");
    w.start();
    EXPECT_EQ(Mods::i().all().back().problem, "it needs lib_ice 2.0, but 1.4 is there");
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
}

TEST(Tasks, M11AddALanguage) {
    SmallGame w;
    w.mod("bob_french", "languages/bob_french.lua", "Data.fr.start_game = \"Commencer\"\nData.fr.cinder_bow = \"Arc de braise\"\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"languages\").fr.start_game .. require(\"languages\").en.start_game"), "\"CommencerStart game\"");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, M12ReplaceAShader) {
    SmallGame w;
    w.write("game/game/water.frag", "source");
    w.write("made/game/water.frag.spv", "compiled");
    w.layers.push_back({.name = "game", .path = w.dir / "made"});
    w.mod("bob_frost", "game/water.frag", "source of bob");
    w.mod("bob_frost", "game/water.frag.spv", "compiled by bob");
    w.start();
    EXPECT_EQ(World::text("game/water.frag"), "compiled by bob");
    EXPECT_EQ(w.problems(), "");
    w.remove("user/mods/bob_frost/game/water.frag.spv");
    w.update();
    EXPECT_EQ(World::text("game/water.frag"), "source of bob") << "Whoever loads it can say what is missing";
}

TEST(Tasks, M14PlayModsOfOthers) {
    SmallGame w;
    w.write("user/mods/frost.zip",
            Zip{{{.name = "Frost Weapons/mod.txt", .content = "id = bob_frost\n"}, {.name = "Frost Weapons/icons/gold.png", .content = "zip"}}}.bytes);
    w.write("workshop/456/mod.txt", "id = carl_ice\n");
    w.write("workshop/456/sounds/select.wav", "workshop");
    w.mod_folders = {w.dir / "workshop"};
    w.start();
    EXPECT_EQ(Mods::i().used(), "bob_frost, carl_ice");
    EXPECT_EQ(World::text("icons/gold.png") + World::text("sounds/select.wav"), "zipworkshop");
    EXPECT_EQ(w.problems(), "");
    const auto& layers = Files::i().layers();
    EXPECT_TRUE(layers[layers.size() - 2].watched) << "Mods of the player are what he may work on";
    EXPECT_FALSE(layers.back().watched);
}

TEST(Tasks, D6TestWithOwnFiles) {
    const TempDir dir;
    const ScopedEnv no_user_dir{"MLE_USER_DIR", ""};
    std::filesystem::create_directories(dir / "files/weapons");
    std::ignore = writeFileAtomic(dir / "files/weapons/club.lua", "Data.weapon.club = { display_name = \"Club\", damage = 5 }");
    const Core core{{.user_dir = dir / "user", .layers = {{.name = "test", .path = dir / "files"}}}};
    Lua lua;
    lua.init();
    const auto club_r = lua.require("weapons/club");
    ASSERT_TRUE(club_r.has_value());
    EXPECT_EQ(lua::read<GameData>(*club_r).value_or(GameData{}).weapons["club"].damage, 5);
}
