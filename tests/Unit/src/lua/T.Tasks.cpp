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

TEST(Tasks, M2TwoModsChangeOneWeapon) {
    SmallGame w;
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\n");
    w.mod("carl_ice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.model.scale = 2\n");
    for (const usize place : {0U, 1U}) {
        w.start();
        EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 12);
        EXPECT_EQ(w.data().weapons.at("cinder_bow").model.value_or(Model{}).scale, 2);
        EXPECT_EQ(w.errors() + w.problems(), "");
        Mods::i().move("carl_ice", place);
    }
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

TEST(Tasks, M7TwoModsWithTheSameFile) {
    SmallGame w;
    w.mod("alice_bows", "icons/gold.png", "alice");
    w.mod("bob_frost", "icons/gold.png", "bob");
    w.mod("alice_bows", "weapons/alice_bows_long.lua", "Data.weapon.long_bow = { display_name = \"Alice\" }\n");
    w.mod("bob_frost", "weapons/bob_frost_bow.lua", "Data.weapon.long_bow = { display_name = \"Bob\" }\n");
    w.start();
    EXPECT_EQ(World::text("icons/gold.png"), "bob");
    EXPECT_EQ(w.data().weapons.at("long_bow").display_name, "Alice");
    EXPECT_EQ(w.problems(), "mods/alice_bows/icons/gold.png is not used, because mods/bob_frost/icons/gold.png lies above it\n");
    EXPECT_EQ(w.errors(),
              "mods/bob_frost/weapons/bob_frost_bow.lua:1: Data.weapon.long_bow is there already, from mods/alice_bows/weapons/alice_bows_long.lua. To change "
              "it, write weapons/alice_bows_long.patch.lua\n");
    w.write("user/mods/bob_frost/mod.txt", "id = bob_frost\nafter = alice_bows\n");
    w.start();
    EXPECT_EQ(w.problems(), "") << "Bob means it";
}

TEST(Tasks, M8RemoveAnEnemy) {
    SmallGame w;
    w.mod("bob_frost", "enemies/skitters.patch.lua", "Data.entity.thorn_skitter = nil\n");
    w.start();
    const auto data = w.data();
    EXPECT_FALSE(data.entities.contains("thorn_skitter"));
    ASSERT_EQ(data.biomes.at("forest").wave_table[1].enemies.size(), 1U);
    EXPECT_EQ(data.biomes.at("forest").wave_table[1].enemies[0].name, "goblin");
    EXPECT_EQ(w.errors(),
              "game/biomes/forest.lua:5: biome.forest.wave_table[2].enemies[1].name: there is no entity.thorn_skitter any more, because of "
              "mods/bob_frost/enemies/skitters.patch.lua\n");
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

TEST(Tasks, M10MakeMistakes) {
    SmallGame w;
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = \"12\"\n");
    w.mod("bob_frost", "ui/Hud.lua", "local Hud = {}\nfunction Hud.title() end\nold function Hud.boss() end\nreturn Hud\n");
    w.mod("bob_frost", "ui/Minimap.lua", "local Map = {}\n");
    w.mod("bob_frost", "icons/gold.png", "new gold");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Hud\").title(\"1\") .. require(\"ui/Minimap\").size"), "\"game 1100\"");
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 10);
    EXPECT_EQ(World::text("icons/gold.png"), "new gold") << "Everything else of the mod is there";
    EXPECT_EQ(w.errors(),
              "mods/bob_frost/ui/Hud.lua:3: '=' expected near 'function'\n"
              "mods/bob_frost/ui/Minimap.lua neither returns something nor writes into Data. Is the return at its end missing?\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.damage: expected a number, got \"12\"\n");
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

TEST(Tasks, M13PlayANewVersionOfTheGame) {
    SmallGame w;
    w.version = "1.4";
    w.write("user/mods/bob_frost/mod.txt", "id = bob_frost\nversion = 1.2\ngame = 1.3\n");
    w.mod("bob_frost", "ui/Minimap.lua", "return { size = 50 }\n");
    w.mod("bob_frost", "ui/Hud.lua", "return { title = function() end }\n");  // The new game has one function more.
    w.mod("bob_frost", "weapons/fire_bow.patch.lua", "Data.weapon.fire_bow.damage = 1\n");
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.power = 1\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Minimap\").size .. require(\"ui/Hud\").title(1)"), "\"50game 1\"");
    EXPECT_EQ(w.data().weapons.size(), 1U);
    EXPECT_EQ(w.problems(),
              "mods/bob_frost/ui/Hud.lua replaces a file and was made for version 1.3 of the game, but this is 1.4 (and 1 more like this in the same folder)\n"
              "mods/bob_frost/weapons/fire_bow.patch.lua: there is no file \"weapons/fire_bow.lua\", did you mean \"weapons/cinder_bow.lua\"?\n");
    EXPECT_EQ(w.errors(),
              "mods/bob_frost/ui/Hud.lua needs everything that ui/Hud.lua has, but it has no boss. To change only a part, write ui/Hud.patch.lua\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.power: nothing reads this key\n");
    EXPECT_EQ(Mods::i().used(), "bob_frost 1.2") << "A save game has this text, so the game notices when a mod is missing";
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

TEST(Tasks, D1AddAnEnemy) {
    SmallGame w;
    w.start();
    EXPECT_EQ(w.data().entities.size(), 3U);
    w.write("game/enemies/frost_wolf.lua", "Data.entity.frost_wolf = { model = { path = \"enemies/frost_wolf.glb#Wolf\" } }\n");
    w.write("game/enemies/frost_wolf.glb", "model");
    w.update();
    EXPECT_EQ(w.loaded, (std::vector<std::string>{"enemies/frost_wolf.lua", "data.lua"}));
    EXPECT_EQ(w.data().entities.at("frost_wolf").model.value_or(Model{}).path.part(), "Wolf");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, D2NameFilesInLua) {
    struct Wolf {
        Model model;
        FileName icon;
        std::map<std::string, FileName> audio;
        FileName font;
        FileName shader;

        void read(lua::TableReader& r) {
            r.req("model", model);
            r.req("icon", icon);
            r.req("audio", audio);
            r.req("font", font);
            r.req("shader", shader);
        }
    };
    struct Enemies {
        std::map<std::string, Wolf> entities;

        void read(lua::TableReader& r) { r.opt("entity", entities); }
    };
    World w;
    w.write("game/enemies/frost_wolf.lua", R"lua(local ai = require("game/ai/common")                               -- another Lua file
Data.entity.frost_wolf = {
	model = {
		path = "enemies/frost_wolf.glb#Wolf",                     -- a part of a model
		animations = { running = "enemies/frost_wolf.glb#Run" },   -- an animation
	},
	icon = "enemies/frost_wolf.png",
	audio = { hurt = "sounds/combat_enemy_hurt_group_01.wav" },
	font = "mle/fonts/JetBrainsMonoNerdFont-Regular.ttf",
	shader = "game/wisp_static.vert",
}
)lua");
    w.write("game/game/ai/common.lua", "return {}\n");
    for (const std::string file : {"enemies/frost_wolf.glb", "enemies/frost_wolf.png", "sounds/combat_enemy_hurt_group_01.wav"}) {
        w.write("game/" + file, "x");
    }
    w.start();
    const auto read = [&] { return lua::read<Enemies>(*w.lua->require("enemies/frost_wolf")).value_or(Enemies{}).entities; };
    EXPECT_TRUE(read().empty());
    EXPECT_EQ(w.errors(), "enemies/frost_wolf.lua:10: entity.frost_wolf.shader: there is no file \"game/wisp_static.vert\"\n");
    w.write("game/game/wisp_static.vert", "x");
    w.update();
    EXPECT_EQ(read().at("frost_wolf").model.animations.at("running").part(), "Run");
    EXPECT_EQ(w.errors() + w.problems(), "");
}

TEST(Tasks, D3NameFilesInCpp) {
    SmallGame w;
    w.write("game/credits.txt", "Everybody");
    w.start();
    EXPECT_EQ(Files::i().read("weapons/bows.glb"), (Bytes{'m', 'o', 'd', 'e', 'l'}));
    EXPECT_EQ(Files::i().readText("credits.txt"), "Everybody");
    auto music_r = Files::i().open("sounds/select.wav");
    ASSERT_TRUE(music_r.has_value());
    Bytes part(3);
    EXPECT_EQ(music_r->read(2, part), 3U);
    EXPECT_EQ(part, (Bytes{'u', 'n', 'd'}));
    EXPECT_EQ(Files::i().list("weapons", ".glb"), std::vector<std::string>{"weapons/bows.glb"});
    EXPECT_TRUE(w.lua->require("ui/Hud").has_value());
    const auto path = w.data().weapons.at("cinder_bow").model.value_or(Model{}).path;
    EXPECT_EQ(path.file(), "weapons/bows.glb");
    EXPECT_EQ(path.part(), "cinder_bow");
}

TEST(Tasks, D4ChangeFilesOfTheEngine) {
    SmallGame w;
    w.write("game/mle/colors.patch.lua", "local colors = require(\"mle/colors\")\ncolors.gold = Color(\"#FFC83C\")\n");
    w.write("game/mle/fonts/JetBrainsMonoNerdFont-Regular.ttf", "another font");
    w.start();
    EXPECT_EQ(w.eval("Colors.gold == Color(\"#FFC83C\")"), "true");
    EXPECT_EQ(World::text("mle/fonts/JetBrainsMonoNerdFont-Regular.ttf"), "another font");
    EXPECT_EQ(w.errors() + w.problems(), "");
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

TEST(Tasks, D8MakeMistakesInNames) {
    SmallGame w;
    w.write("game/char/Neutral Idle.glb", "model");
    w.write("game/Icons/gold.png", "gold");
    w.start();
    EXPECT_EQ(Files::i().whyMissing("Weapons/bows.glb"), "there is no file \"Weapons/bows.glb\", did you mean \"weapons/bows.glb\"?");
    EXPECT_EQ(Files::i().problems(),
              std::vector<std::string>{"game: char/Neutral Idle.glb cannot be used, names of files may only have a-z, A-Z, 0-9, _ - and ."});
#ifndef _WIN32
    EXPECT_EQ(Files::i().list("Icons"), std::vector<std::string>{"Icons/gold.png"}) << "Another folder than icons";
#endif
}

TEST(Tasks, D9MakeASecondGame) {
    const TempDir dir;
    const ScopedEnv no_user_dir{"MLE_USER_DIR", ""};
#ifdef _WIN32
    const ScopedEnv data{"APPDATA", dir.path().string()};
#else
    const ScopedEnv data{"XDG_DATA_HOME", dir.path().string()};
#endif
    std::filesystem::create_directories(dir / "Somebody/First/mods/bob");
    std::ignore = writeFileAtomic(dir / "Somebody/First/mods/bob/mod.txt", "id = bob");
    for (const auto& [name, mods] : std::vector<std::pair<std::string, std::string>>{{"First", "bob"}, {"Second", ""}}) {
        const Core core{{.org = "Somebody", .name = name}};
        EXPECT_EQ(Mods::i().used(), mods) << name;
        EXPECT_TRUE(Files::i().has("mle/colors.lua")) << name;
    }
}
