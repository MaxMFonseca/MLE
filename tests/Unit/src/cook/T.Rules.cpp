#include <string_view>
#include <tuple>
#include <vector>

#include "TestUtils.h"
#include "mle/cook/Rules.h"

using cook::FileSettings;
using cook::Rules;

TEST(CookRules, PatternsMatchNames) {
    const std::vector<std::tuple<std::string, std::string, bool>> cases{
        {"ui/heart.png", "ui/heart.png", true},
        {"ui/heart.png", "ui/heart.png.png", false},
        {"ui/*.png", "ui/heart.png", true},
        {"ui/*.png", "ui/icons/heart.png", false},
        {"ui/**.png", "ui/icons/red/a.png", true},
        {"ui/**.png", "ui/heart.png", true},
        {"ui/**.png", "gui/heart.png", false},
        {"**.glb", "orc.glb", true},
        {"**.glb", "enemies/orc.glb", true},
        {"**/icons/*", "ui/red/icons/a.png", true},
        {"**/icons/*", "icons/a.png", true},
        {"**/icons/*", "noicons/a.png", false},
        {"enemies/**/a.glb", "enemies/a.glb", true},
        {"enemies/**/a.glb", "enemies/x/y/a.glb", true},
        {"enemies/**/a.glb", "enemies/xa.glb", false},
        {"orc?.glb", "orc1.glb", true},
        {"orc?.glb", "orc.glb", false},
        {"orc?.glb", "orc/.glb", false},
        {"*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", false},
        {"", "", true},
        {"", "a", false},
    };
    for (const auto& [pattern, name, expected] : cases) {
        EXPECT_EQ(cook::matches(pattern, name), expected) << pattern << " and " << name;
    }
}

TEST(CookRules, TheFirstLineCountsForEachValue) {
    const auto rules_r = Rules::parse("cook.lua", R"(return {
        { match = "enemies/boss.glb", triangles = 20000 },
        { match = "enemies/*.glb", triangles = 4000, max_texture = 1024 },
        { match = "**.glb", lods = 2, max_texture = 512, mips = false },
        { match = "ui/*.png", format = "rgba8", use = "normal", premultiplied = false },
    })");
    ASSERT_TRUE(rules_r.has_value()) << rules_r.error();
    const auto boss = rules_r->of("enemies/boss.glb");
    EXPECT_EQ(boss.triangles, 20'000U);
    EXPECT_EQ(boss.max_texture, 1024U);
    EXPECT_EQ(boss.lods, 2U);
    EXPECT_FALSE(boss.mips);
    EXPECT_TRUE(boss.compressed) << "Nobody says something else.";
    const auto icon = rules_r->of("ui/heart.png");
    EXPECT_FALSE(icon.compressed);
    EXPECT_EQ(icon.use, cook::TextureUse::NORMAL);
    EXPECT_FALSE(icon.premultiplied);
    EXPECT_TRUE(rules_r->of("ui/heart.jpg").compressed);
}

TEST(CookRules, MistakesHaveAFileAndALine) {
    const auto error = [](std::string_view code) {
        const auto rules_r = Rules::parse("res/cook.lua", code);
        return rules_r ? "nothing" : rules_r.error();
    };
    EXPECT_EQ(error("return {}"), "nothing");
    EXPECT_EQ(error("return {\n    { match = \"*.png\", tringles = 5 },\n}"),
              "res/cook.lua:2: [1].tringles: nothing reads this key, did you mean \"triangles\"?");
    EXPECT_EQ(error("return {\n    { triangles = 5 },\n    { match = \"a\", lods = 9 },\n}"),
              "res/cook.lua:2: [1].match: this key has to be there\nres/cook.lua:3: [2].lods: expected a number from 1 to 4, got 9");
    EXPECT_EQ(error("return {\n    { match = \"a\", format = \"bc7\" },\n}"), "res/cook.lua:2: [1].format: expected compressed or rgba8, got \"bc7\"");
    EXPECT_EQ(error("return {\n    { match = \"a\"\n"), "res/cook.lua:3: '}' expected (to close '{' at line 2) near '<eof>'");
    EXPECT_EQ(error("return 5"), "res/cook.lua: expected a list, got 5");
    EXPECT_EQ(error("return { match = \"a\" }"), "res/cook.lua: expected a list, got a table with the key \"match\"");
    EXPECT_EQ(error(""), "res/cook.lua: expected a list, got nil");
    EXPECT_EQ(error("local a = require(\"a\")\nreturn {}"), "res/cook.lua:1: there is no global \"require\"") << "It runs without the game.";
}

/// A mistake in a pattern would only show itself by large files.
TEST(CookRules, KnowsWhichLinesAreForNoFile) {
    const auto rules_r = Rules::parse("cook.lua", "return {\n    { match = \"ui/*.png\" },\n    { match = \"iu/*.png\" },\n    { match = \"**.glb\" },\n}");
    ASSERT_TRUE(rules_r.has_value()) << rules_r.error();
    const std::vector<std::string> names{"ui/heart.png", "ui/icons/sword.png"};
    EXPECT_EQ(rules_r->unused(names),
              (std::vector<std::string>{"cook.lua:3: [2].match: no file matches \"iu/*.png\"", "cook.lua:4: [3].match: no file matches \"**.glb\""}));
    EXPECT_TRUE(Rules{}.unused(names).empty());
}

TEST(CookRules, SettingsForOneFile) {
    const auto parse = [](std::string_view code) { return FileSettings::parse("Pack1.glb.lua", code); };
    const auto error = [&](std::string_view code) {
        const auto settings_r = parse(code);
        return settings_r ? "nothing" : settings_r.error();
    };
    const auto settings_r = parse(R"(return { triangles = 100, clips = { Cast = { events = { { 0.5, "release" } } } } })");
    ASSERT_TRUE(settings_r.has_value()) << settings_r.error();
    EXPECT_EQ(settings_r->triangles, 100U);
    EXPECT_TRUE(settings_r->clips.at("Cast").loop);
    EXPECT_EQ(settings_r->clips.at("Cast").events.at(0).name, "release");
    EXPECT_EQ(error("return {\n    clips = { Cast = { events = {\n        { 0.5 },\n        { -1, \"x\" } } } },\n}"),
              "Pack1.glb.lua:3: clips.Cast.events[1][2]: this key has to be there\nPack1.glb.lua:4: clips.Cast.events[2][1]: expected at least 0, got -1");
    EXPECT_EQ(error("return { clip = {} }"), "Pack1.glb.lua:1: clip: nothing reads this key, did you mean \"clips\"?");
    const auto with_dots_r = parse("return {\n    clips = {\n        [\"orc.Walk\"] = {},\n        [\"orc.Run\"] = {} } }");
    EXPECT_EQ(with_dots_r->mistake({"clips", "orc.Walk"}, "no"), "Pack1.glb.lua:3: clips[\"orc.Walk\"]: no") << "Blender likes such names.";
}
