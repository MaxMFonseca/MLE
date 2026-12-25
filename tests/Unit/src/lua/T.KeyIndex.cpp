#include <algorithm>

#include "TestUtils.h"
#include "mle/lua/KeyIndex.h"

namespace {
/// Where a key of the file data.lua is, or 0 when nobody knows.
usize lineOf(std::string_view path, std::string_view code) {
    return lua::KeyIndex{code, "data"}.find(path).value_or(0);
}
}  // namespace

TEST(KeyIndexTest, FindsKeysByPath) {
    const auto* code = R"(return {
    bow = {
        damage = 5,
        attacks = {
            { damage = 1 },
            {
                damage = 2, speed = 3 },
        },
    },
    sword = {
        damage = 9; ["sharp edge"] = true,
        [10] = "x", [1.5] = "y",
        ["ui.select"] = { volume = 1 },
        select = { volume = 2 },
        [""] = { volume = 3 },
    },
})";
    EXPECT_EQ(lineOf("bow.damage", code), 3U);
    EXPECT_EQ(lineOf("bow.attacks[1].damage", code), 5U);
    EXPECT_EQ(lineOf("bow.attacks[2].damage", code), 7U);
    EXPECT_EQ(lineOf("sword.damage", code), 11U);
    EXPECT_EQ(lineOf("sword[\"sharp edge\"]", code), 11U);
    EXPECT_EQ(lineOf("sword[10]", code), 12U);
    EXPECT_EQ(lineOf("sword[1.5]", code), 12U);
    EXPECT_EQ(lineOf("sword[\"ui.select\"].volume", code), 13U);
    EXPECT_EQ(lineOf("sword[\"\"].volume", code), 15U);
    EXPECT_EQ(lineOf("bow", code), 2U);
    EXPECT_EQ(lineOf("", code), 0U);
}

TEST(KeyIndexTest, GivesTheTableAroundAKeyThatIsNotThere) {
    const auto* code = R"(return {
    light = { radius = 1 },
    glow = {
        size = 2,
    },
})";
    EXPECT_EQ(lineOf("glow.radius", code), 3U);  // The same name somewhere else means nothing.
    EXPECT_EQ(lineOf("glow.size.x.y", code), 4U);
    EXPECT_EQ(lineOf("radius", code), 0U);
    EXPECT_EQ(lineOf("anything", "local M = make() return M"), 0U);
}

TEST(KeyIndexTest, KnowsWhatIsWrittenIntoData) {
    const auto* code = R"(Data.weapon.bow = {
    damage = 5,
}
Data.weapon.bow.model = { scale = 2 }
Data.weapon["big-bow"] = {
    damage = 6,
}
Data.weapon.bow.damage = 7)";
    EXPECT_EQ(lineOf("weapon.bow.damage", code), 8U);  // Only the last one counts.
    EXPECT_EQ(lineOf("weapon.bow.model.scale", code), 4U);
    EXPECT_EQ(lineOf("weapon[\"big-bow\"].damage", code), 6U);
    EXPECT_EQ(lineOf("weapon.bow", code), 1U);
}

TEST(KeyIndexTest, KnowsWhatAPatchChanges) {
    const auto* code = R"(local data = require("data")
data.weapon.bow.damage = 1
for _, weapon in pairs(data.weapon) do
    weapon.price = 2
end
require "data".weapon.sword.damage = 3
local other = require("other")
other.weapon.bow.speed = 4
return data)";
    EXPECT_EQ(lineOf("weapon.bow.damage", code), 2U);
    EXPECT_EQ(lineOf("weapon.bow.price", code), 4U);
    EXPECT_EQ(lineOf("weapon.sword.damage", code), 6U);
    EXPECT_EQ(lineOf("weapon.bow.speed", code), 0U);
}

TEST(KeyIndexTest, KnowsTheKeyOfALoop) {
    const auto* code = R"(local bows = {
    short = { damage = 1 },
    long = {
        damage = 2,
    },
}
for name, bow in pairs(bows) do
    bow.kind = "bow"
    Data.weapon[name] = bow
end
for name in pairs(bows) do
    Data.toy[name] = bows[name]
    Data.arrow[name .. "_arrow"] = bows[name]
end)";
    EXPECT_EQ(lineOf("weapon.long.damage", code), 4U);
    EXPECT_EQ(lineOf("weapon.long.kind", code), 8U);
    EXPECT_EQ(lineOf("toy.short.damage", code), 2U);
    EXPECT_EQ(lineOf("arrow.short_arrow.damage", code), 13U);  // Nobody knows which one it is.
}

TEST(KeyIndexTest, FollowsLocalVariables) {
    const auto* code = R"(local wolf = { hp = 1 }
local bear, cub = {
    hp = 2,
}, { hp = 3 }
bear.speed = 4
local bear_again = bear
local names = {}
names.wolf = wolf
wolf = { hp = 9 }
return {
    bear = bear_again,
    wolf = names.wolf,
    all = { cub, names },
})";
    EXPECT_EQ(lineOf("bear.hp", code), 3U);
    EXPECT_EQ(lineOf("bear.speed", code), 5U);
    EXPECT_EQ(lineOf("wolf.hp", code), 1U);
    EXPECT_EQ(lineOf("all[1].hp", code), 4U);
    EXPECT_EQ(lineOf("all[2].wolf.hp", code), 1U);
    EXPECT_EQ(lineOf("bear.jump", code), 11U);
}

TEST(KeyIndexTest, FindsKeysInTheArgumentsOfAFunction) {
    const auto* code = R"(local base = { hp = 1 }
return {
    wood = table.merged(base, { roughness = 1 }),
    stone = table.merged(base, {
        roughness = 2,
    }),
    page = element {
        text { size = 3 },
        button("ok", { size = 4 }).style,
    },
    either = nothing or { size = 5 },
})";
    EXPECT_EQ(lineOf("wood.roughness", code), 3U);
    EXPECT_EQ(lineOf("stone.roughness", code), 5U);
    EXPECT_EQ(lineOf("stone.hp", code), 1U);
    EXPECT_EQ(lineOf("page[1].size", code), 8U);
    EXPECT_EQ(lineOf("page[2].size", code), 9U);
    EXPECT_EQ(lineOf("either.size", code), 11U);
}

// A wrong line is worse than none, so it is the one of the table around it.
TEST(KeyIndexTest, GivesNoLineOfAKeyThatItIsNotSureOf) {
    const auto* maybe = R"(local bow = {
    damage = 1,
    speed = 2,
}
if hard then
    bow.damage = 3
end
return {
    bow = bow,
})";
    EXPECT_EQ(lineOf("bow.damage", maybe), 9U);
    EXPECT_EQ(lineOf("bow.speed", maybe), 3U);

    const auto* two = R"(return {
    bow = merge({ damage = 1 },
        { damage = 2 }),
})";
    EXPECT_EQ(lineOf("bow.damage", two), 2U);

    const auto* early = R"(if simple then
    return { damage = 1 }
end
return { damage = 2 })";
    EXPECT_EQ(lineOf("damage", early), 0U);

    const auto* in_function = R"(local M = { hp = 1 }
function M.set(self)
    M.hp = 2
    return { hp = 3 }
end
return M)";
    EXPECT_EQ(lineOf("hp", in_function), 1U);
    EXPECT_EQ(lineOf("set", in_function), 2U);
}

TEST(KeyIndexTest, IsNotConfusedByTheCodeAround) {
    const auto* code = R"(-- comment = { with = { "a table" }
--[[ block = {
]] local text = "{ in = { text" .. '\'{' .. [==[ { [[ ]==]
local function make(t, n) if n == 1 then return { made = { 1 } } end return t end
return {
    first = make({ inner = 1 }, 2), second = a.b["x"][1] + f { nested = { 3 } },
    on_hit = function(self, a, b)
        local t = { x = 1, y = { z = 2 } }
        for i = 1, 10 do t.x = i end
        while true do repeat t.x = 5 until t.x == 5 break end
        return t, a
    end,
    third = a == b and c or { deep = 5 },
    fourth = { "say \" }", 'and \' }' },
    fifth = 5,
})";
    EXPECT_EQ(lineOf("first.inner", code), 6U);
    EXPECT_EQ(lineOf("second", code), 6U);
    EXPECT_EQ(lineOf("on_hit", code), 7U);
    EXPECT_EQ(lineOf("third.deep", code), 13U);
    EXPECT_EQ(lineOf("fifth", code), 15U);
    EXPECT_EQ(lineOf("block", code), 0U);
    EXPECT_EQ(lineOf("in", code), 0U);
    EXPECT_EQ(lineOf("made", code), 0U);
}

TEST(KeyIndexTest, FindsKeysThatAreInATableTwice) {
    const auto find = [](std::string_view code) {
        std::string ret;
        for (const auto& key : lua::KeyIndex::findDoubleKeys(code)) {
            ret += fmt::format("{}: {} is in line {} too\n", key.line, key.name, key.first_line);
        }
        return ret;
    };
    EXPECT_EQ(find(R"(return {
    bow = { hp = 1, ["sharp edge"] = 1, [5] = 1 },
    sword = { hp = 1, ["sharp edge"] = 1, [5] = 1,
        ["hp"] = 2, [5] = 2 },
    bow = { hp = 1 },
})"),
              "4: hp is in line 3 too\n4: [5] is in line 3 too\n5: bow is in line 2 too\n");
    EXPECT_EQ(find("Data.weapon.bow = {}\nData.weapon.sword = {}\nData.armor.bow = {}\nData.weapon.bow = {}"), "4: weapon.bow is in line 1 too\n");
    EXPECT_EQ(find("Data.weapon.bow = {} Data.weapon.bow.hp = 1 Data.weapon.bow.hp = 2"), "");
    EXPECT_EQ(find("if hard then Data.weapon.bow = {} else Data.weapon.bow = {} end"), "");
    EXPECT_EQ(find("return { [a] = 1, [a] = 2, { x = 1 }, { x = 1 }, f = function() return { x = 1 } end }"), "");
}

TEST(KeyIndexTest, SurvivesBrokenCode) {
    std::string nested = "return ";
    std::string functions;
    for (int i = 0; i < 10'000; ++i) {
        nested += "{ a = ";
        functions += "return function() ";
    }
    for (const std::string& code : std::vector<std::string>{"{",
                                                            "}",
                                                            "{{{{",
                                                            "return {a",
                                                            "return {a =",
                                                            "return {[",
                                                            "return {['a'",
                                                            "return { f = function(",
                                                            "'",
                                                            "[[",
                                                            "--[[",
                                                            "[==",
                                                            "\\",
                                                            "{ 'a\\",
                                                            "return { a = {}, b = } }",
                                                            "{ [1 = 2 }",
                                                            "= = {,,;;}",
                                                            "\xff\xfe{",
                                                            "local",
                                                            "local a,",
                                                            "local = ",
                                                            "for",
                                                            "for a in",
                                                            "function",
                                                            "function a.",
                                                            "a.",
                                                            "a.b.",
                                                            "a[",
                                                            "require",
                                                            "require(",
                                                            "require('data').",
                                                            "return a.",
                                                            "f(",
                                                            "f(a",
                                                            "a:",
                                                            "return -",
                                                            "::",
                                                            "0x",
                                                            "1e",
                                                            "end end end",
                                                            "until",
                                                            "if",
                                                            std::string(30'000, '{'),
                                                            std::string(30'000, '('),
                                                            nested,
                                                            functions}) {
        std::ignore = lineOf("a.b[1].nothing", code);
        EXPECT_TRUE(lua::KeyIndex::findDoubleKeys(code).empty()) << code.substr(0, 100);
    }
}

TEST(KeyIndexTest, KnowsTheOrderOfTheKeys) {
    for (const auto* code : {
             "return { b = { z = 1, a = 2 }, a = { m = 3 } }",
             "return {\n    b = {\n        z = 1,\n        a = 2,\n    },\n    a = { m = 3 },\n}",
             "local b = { z = 1, a = 2 }\nlocal M = { b = b }\nM.a = { m = 3 }\nreturn M",
         }) {
        const lua::KeyIndex index{code, "data"};
        const auto place_of = [&](std::string_view path) { return index.placeOf(path).value_or(index.size()); };
        EXPECT_LT(place_of("b.z"), place_of("b.a")) << code;
        EXPECT_LT(place_of("b.a"), place_of("a.m")) << code;
        EXPECT_LT(place_of("a.m"), index.size()) << code;
        EXPECT_FALSE(index.placeOf("a.z").has_value()) << code;
    }
}

TEST(KeyIndexTest, FindsTexts) {
    const auto found = [](std::string_view code) {
        std::string ret;
        for (const auto& [text, line, is_begin, is_end] : lua::findTexts(code)) {
            ret += fmt::format("{}:{}{}{} ", line, is_end ? "..." : "", text, is_begin ? "..." : "");
        }
        return ret;
    };
    EXPECT_EQ(found("a = \"x.png\" -- \"y.png\"\nlocal b = { 'z',\n[[w]] }"), "1:x.png 2:z 3:w ");
    EXPECT_EQ(found("a = \"ui/\" .. name .. \"_big\" .. '.png', \"b\""), "1:ui/... 1:..._big... 1:....png 1:b ");
    EXPECT_EQ(found("say(\"it\\\"s\"):f(1.5)"), "1:it\\\"s ");
    EXPECT_EQ(found("\"a"), "1:a ");
    EXPECT_EQ(found(""), "");
}

TEST(KeyIndexTest, FindsTheTableWithTheMostKeysInCommon) {
    const lua::KeyIndex index{R"(local first = { text = "a", size = 1 }
return function(o)
    return { text = "b", color = "red",
        { text = "c", size = 3, on_click = function() o.text = { other = 1 } end },
        { size = 4 },
        { text = "c", size = 5 },
    }
end)",
                              "data"};
    const auto lines = [&](const std::string& key, const std::set<std::string>& names, usize first = 0, usize last = 100) {
        const auto found = index.findInTables(key, names, first, last);
        return found ? fmt::format("{} {}", found->line, found->other_line) : "?";
    };
    EXPECT_EQ(lines("text", {"text", "color", "[1]", "[2]", "[3]"}), "3 0");
    EXPECT_EQ(lines("size", {"text", "size", "on_click"}), "4 0");
    EXPECT_EQ(lines("size", {"text", "size"}), "1 6") << "two are equally good";
    EXPECT_EQ(lines("size", {"text", "size"}, 2, 8), "6 0");
    EXPECT_EQ(lines("size", {"size"}), "5 0") << "the others have a text, and this one does not";
    EXPECT_EQ(lines("on_click", {}), "4 0");
    EXPECT_EQ(lines("width", {"width"}), "?");
}

TEST(KeyIndexTest, SplitsAndJoinsPaths) {
    using Names = std::vector<std::string>;
    const std::map<std::string, Names> paths{
        {"wolf.attacks[2].damage", {"wolf", "attacks", "[2]", "damage"}},    {"[1][2]", {"[1]", "[2]"}},           {"a", {"a"}}, {"", {}},
        {"events[\"ui.select\"].volume", {"events", "ui.select", "volume"}}, {"[\"a b\"][1.5]", {"a b", "[1.5]"}},
    };
    for (const auto& [path, names] : paths) {
        EXPECT_EQ(lua::splitPath(path), names) << path;
        EXPECT_EQ(std::ranges::fold_left(names, std::string{}, lua::joinPath), path);
    }
    for (const auto* broken : {"[", "[\"", "[\"a", ".", "..", "a.", "a[", ".["}) {
        EXPECT_FALSE(lua::splitPath(broken).empty()) << broken;
    }
}

/// Some editors on Windows put three bytes in front of a file.
TEST(KeyIndexTest, SkipsAByteOrderMark) {
    EXPECT_EQ(lineOf("weapon.bow.damage",
                     "\xEF\xBB\xBF"
                     "Data.weapon.bow = {\n\tdamage = 5,\n}\n"),
              2U);
}

/// Data.weapns.bow is the most likely typo of all, and then nobody reads "weapns".
TEST(KeyIndexTest, AKindBeginsWithItsFirstThing) {
    EXPECT_EQ(lineOf("weapns", "-- A new one\nData.weapns.bow = {}\nData.weapns.club = {}\n"), 2U);
    EXPECT_EQ(lineOf("weapon", "Data.weapns.bow = {}\n"), 0U);
}
