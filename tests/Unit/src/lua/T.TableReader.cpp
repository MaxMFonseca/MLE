#include "LuaTest.h"
#include "mle/lua/TableReader.h"

namespace {
enum class Element : u8 { PHYSICAL, FIRE, COLD };

struct Attack {
    f32 damage = 1.0F;
    std::optional<f32> delay;

    void read(lua::TableReader& r) {
        r.req("damage", damage, {.min = 0});
        r.opt("delay", delay, {.min = 0, .max = 10});
    }
};

struct Weapon {
    std::string name;
    f32 speed = 1.5F;
    Element element = Element::PHYSICAL;
    Attack main;
    std::vector<Attack> attacks;
    std::map<std::string, Attack> skills;
    std::vector<std::string> tags{"default"};
    vec2f size{1.0F};

    void read(lua::TableReader& r) {
        r.req("name", name);
        r.opt("speed", speed, {.min = 0.1});
        r.opt("element", element);
        r.opt("main", main);
        r.opt("attacks", attacks);
        r.opt("skills", skills);
        r.opt("tags", tags);
        r.opt("size", size, {.max = 100});
    }
};

class TableReaderTest : public LuaTest {
  protected:
    /// Errors, each without the stack.
    std::vector<std::string> takeErrors() {
        auto errors = lua_.errors();
        lua_.clearErrors();
        std::ranges::sort(errors);
        return errors;
    }
    using Errors = std::vector<std::string>;
};
}  // namespace

TEST_F(TableReaderTest, ReadsEverythingThatIsThere) {
    write("bow", R"(return {
        name = "Bow", element = "fire", size = { 2, 3 }, tags = { "ranged", "wood" },
        main = { damage = 5, delay = 0.5 },
        attacks = { { damage = 6 }, { damage = 7 } },
        skills = { pierce = { damage = 8 } },
    })");
    const auto bow_r = lua::read<Weapon>(*lua_.require("bow"), "bow");
    ASSERT_TRUE(bow_r.has_value());
    EXPECT_EQ(bow_r->name, "Bow");
    EXPECT_EQ(bow_r->speed, 1.5F);
    EXPECT_EQ(bow_r->element, Element::FIRE);
    EXPECT_EQ(bow_r->size, vec2f(2.0F, 3.0F));
    EXPECT_EQ(bow_r->tags, (std::vector<std::string>{"ranged", "wood"}));
    EXPECT_EQ(bow_r->main.damage, 5.0F);
    EXPECT_EQ(bow_r->main.delay, 0.5F);
    ASSERT_EQ(bow_r->attacks.size(), 2U);
    EXPECT_EQ(bow_r->attacks[1].damage, 7.0F);
    EXPECT_FALSE(bow_r->attacks[1].delay.has_value());
    EXPECT_EQ(bow_r->skills.at("pierce").damage, 8.0F);
    EXPECT_TRUE(lua_.errors().empty());
}

TEST_F(TableReaderTest, ShowsAllMistakesWithTheirLines) {
    write("bow", R"(return {
    speed = "fast",
    element = "fier",
    main = {
        delay = 11,
    },
    attacks = {
        { damage = 6 },
        { damage = -7 },
    },
    skills = { pierce = { damage = {} } },
    tags = { "a", 5, 6 },
})");
    EXPECT_EQ(lua::read<Weapon>(*lua_.require("bow"), "bow").error(), Result::LUA_ERROR);
    EXPECT_EQ(takeErrors(), (Errors{
                                "bow.lua: bow.name: this key has to be there",
                                "bow.lua:11: bow.skills.pierce.damage: expected a number, got a table",
                                "bow.lua:12: bow.tags[2]: expected a text, got 5",
                                "bow.lua:12: bow.tags[3]: expected a text, got 6",
                                "bow.lua:2: bow.speed: expected a number, got \"fast\"",
                                "bow.lua:3: bow.element: expected physical, fire or cold, got \"fier\"",
                                "bow.lua:4: bow.main.damage: this key has to be there",
                                "bow.lua:5: bow.main.delay: expected a number from 0 to 10, got 11",
                                "bow.lua:9: bow.attacks[2].damage: expected at least 0, got -7",
                            }));
}

TEST_F(TableReaderTest, ATypoIsReportedButDoesNotStopTheGame) {
    write("bow", "return {\n  name = 'Bow',\n  sped = 3,\n  main = { damage = 1, xyz = 2 },\n  [1] = 5,\n}");
    const auto bow_r = lua::read<Weapon>(*lua_.require("bow"), "bow");
    ASSERT_TRUE(bow_r.has_value());
    EXPECT_EQ(bow_r->speed, 1.5F);
    EXPECT_EQ(takeErrors(), (Errors{
                                "bow.lua:3: bow.sped: nothing reads this key, did you mean \"speed\"?",
                                "bow.lua:4: bow.main.xyz: nothing reads this key",
                                "bow.lua:5: bow[1]: nothing reads this key",
                            }));
}

TEST_F(TableReaderTest, AWrongValueLeavesTheDefault) {
    const auto table = eval("{ speed = 0, tags = { 1 }, size = { 1, 200 }, attacks = 'none', skills = { a = {} }, main = 7 }");
    Weapon weapon;
    lua::TableReader reader{table, "weapon"};
    weapon.read(reader);
    EXPECT_FALSE(reader.finish()) << "Nothing can be made again without a file";
    EXPECT_FALSE(reader.usable_);
    EXPECT_EQ(weapon.speed, 1.5F);
    EXPECT_TRUE(weapon.tags.empty()) << "A list goes without what is wrong in it";
    EXPECT_EQ(weapon.size, vec2f(1.0F));
    EXPECT_TRUE(weapon.attacks.empty());
    EXPECT_TRUE(weapon.skills.empty());
    EXPECT_EQ(weapon.main.damage, 1.0F);
    EXPECT_EQ(takeErrors().size(), 7U);  // The name is missing too.
}

TEST_F(TableReaderTest, ATextOrAnOptionalWithAWrongValueKeepsItsDefault) {
    const auto table = eval("{ name = {}, tag = {}, limit = 'x' }");
    lua::TableReader reader{table, "weapon"};
    std::string name = "a name that is too long for the small buffer of a string";
    std::optional<std::string> tag = "another name that is too long for the small buffer of a string";
    std::optional<f32> limit = 5.0F;
    reader.opt("name", name);
    reader.opt("tag", tag);
    reader.opt("limit", limit);
    EXPECT_EQ(name, "a name that is too long for the small buffer of a string");
    EXPECT_EQ(tag, "another name that is too long for the small buffer of a string");
    EXPECT_EQ(limit, 5.0F);
    reader.finish();
    EXPECT_EQ(takeErrors().size(), 3U);
}

TEST_F(TableReaderTest, ReadsWhatATableInherits) {
    write("items", R"(
        local base = setmetatable({ name = "Base", speed = 2 }, { __index = { element = "cold" } })
        return setmetatable({ speed = 3 }, { __index = base }))");
    const auto item_r = lua::read<Weapon>(*lua_.require("items"), "item");
    ASSERT_TRUE(item_r.has_value());
    EXPECT_EQ(item_r->name, "Base");
    EXPECT_EQ(item_r->speed, 3.0F);
    EXPECT_EQ(item_r->element, Element::COLD);
}

TEST_F(TableReaderTest, InheritanceCannotHang) {
    write("loop", "local t = {} return setmetatable(t, { __index = t })");
    write("fn", "return setmetatable({}, { __index = function() error('called') end })");
    EXPECT_FALSE(lua::read<Weapon>(*lua_.require("loop"), "loop").has_value());
    EXPECT_EQ(takeErrors(), Errors{"loop.lua: loop.name: this key has to be there"});
    EXPECT_FALSE(lua::read<Weapon>(*lua_.require("fn"), "fn").has_value());
    EXPECT_EQ(takeErrors(), Errors{"fn.lua: fn.name: this key has to be there"});
}

TEST_F(TableReaderTest, AMapGoesWithoutTheBrokenOnes) {
    write("weapons", "return {\n  bow = { name = 'Bow' },\n  sword = { name = 5 },\n  axe = { name = 'Axe' },\n  7,\n}");
    const auto weapons_r = lua::read<std::map<std::string, Weapon>>(*lua_.require("weapons"), "weapons");
    ASSERT_TRUE(weapons_r.has_value());
    ASSERT_EQ(weapons_r->size(), 2U);
    EXPECT_EQ(weapons_r->at("bow").name, "Bow");
    EXPECT_EQ(weapons_r->at("axe").name, "Axe");
    EXPECT_EQ(takeErrors(), (Errors{
                                "weapons.lua:3: weapons.sword.name: expected a text, got 5",
                                "weapons.lua:5: weapons[1]: only names can be keys here, not 1",
                            }));
}

TEST_F(TableReaderTest, NamesTheLineOfAFunctionCall) {
    lua_.setGlobal("attack", [](const sol::object& arg) { return lua::read<Attack>(arg, "attack").has_value(); });
    write("other", "return { attack = { damage = 1 } }");  // It has nothing to do with it.
    ASSERT_TRUE(lua_.require("other").has_value());
    write("ai", "local power = 'much'\n\nlocal ok = attack({ damage = power })\nlocal nothing = attack()\nreturn ok or nothing");
    EXPECT_FALSE(lua_.require("ai")->as<bool>());
    EXPECT_EQ(takeErrors(), (Errors{
                                "ai.lua:3: attack.damage: expected a number, got \"much\"",
                                "ai.lua:4: attack: expected a table, got nil",
                            }));
}

/// Values from other files, from tables that are only used, and from functions
TEST_F(TableReaderTest, NeverNamesTheLineOfAnotherKeyWithTheSameName) {
    write("main", "return {\n  damage = 'ten',\n}");
    write("lib", "return {\n  fast = { { damage = 1 }, { damage = 'two' } },\n  elements = { sword = 'steel' },\n}");
    write("base", "return {\n  main = { damage = 5, delay = 11 },\n}");
    write("weapons", R"(local lib = require("lib")
local function make(name)
    return { name = name, element = lib.elements.sword }
end
local trail = { damage = 5, delay = 3 }
return {
    bow = setmetatable({ name = "Bow", attacks = lib.fast }, { __index = require("base") }),
    sword = make("Sword"),
    axe = {
        name = "Axe",
        attacks = { trail, { damage = 1 } },
        main = require("main"),
    },
})");
    const auto weapons_r = lua::read<std::map<std::string, Weapon>>(*lua_.require("weapons"), "weapons");
    EXPECT_EQ(weapons_r->size(), 3U);
    EXPECT_EQ(takeErrors(), (Errors{
                                "base.lua:2: weapons.bow.main.delay: expected a number from 0 to 10, got 11",
                                "main.lua:2: weapons.axe.main.damage: expected a number, got \"ten\"",
                                "weapons.lua:7: weapons.bow.attacks[2].damage: expected a number, got \"two\"",
                                "weapons.lua:8: weapons.sword.element: expected physical, fire or cold, got \"steel\"",
                            }));
}

TEST_F(TableReaderTest, KnowsTheLinesOfFilesThatComeLater) {
    write("bow", "return {\n  name = 1 }");
    write("sword", "return {\n\n  name = 2 }");
    EXPECT_FALSE(lua::read<Weapon>(*lua_.require("bow"), "bow").has_value());
    EXPECT_FALSE(lua::read<Weapon>(*lua_.require("sword"), "sword").has_value());
    EXPECT_EQ(takeErrors(), (Errors{"bow.lua:2: bow.name: expected a text, got 1", "sword.lua:3: sword.name: expected a text, got 2"}));

    // And of the new version of a file
    std::ignore = lua_.reload(write("sword", "return {\n\n\n  name = 3 }"));
    EXPECT_FALSE(lua::read<Weapon>(*lua_.require("sword"), "sword").has_value());
    EXPECT_EQ(takeErrors(), Errors{"sword.lua:4: sword.name: expected a text, got 3"});
}

/// 0.8F is a bit more than 0.8.
TEST_F(TableReaderTest, ALimitIsAllowedItself) {
    f32 speed = 0.0F;
    vec2f size{};
    int count = 0;
    const auto read = [&](const std::string& code) {
        const auto table = eval(code);
        lua::TableReader r{table, "bow"};
        r.opt("speed", speed, {.min = 0.7, .max = 0.8});
        r.opt("size", size, {.min = 0.7, .max = 0.8});
        r.opt("count", count, {.min = 1, .max = 3});
        EXPECT_FALSE(r.finish());
        return takeErrors();
    };
    EXPECT_EQ(read("{ speed = 0.8, size = { 0.7, 0.8 }, count = 3 }"), Errors{});
    EXPECT_EQ(read("{ speed = 0.7, count = 1 }"), Errors{});
    EXPECT_EQ(read("{ speed = 0.81 }"), Errors{"bow.speed: expected a number from 0.7 to 0.8, got 0.81"});
    EXPECT_EQ(read("{ speed = 0.69, count = 4 }"),
              (Errors{"bow.count: expected a number from 1 to 3, got 4", "bow.speed: expected a number from 0.7 to 0.8, got 0.69"}));
}

/// The names of buses, settings or sounds: only the file knows them.
TEST_F(TableReaderTest, NamesThatOnlyTheFileKnows) {
    struct Sounds {
        f32 volume = 1.0F;
        std::map<std::string, f32> buses;
        std::vector<std::string> keys;

        void read(lua::TableReader& r) {
            r.opt("volume", volume);
            r.opt("[1]", keys.emplace_back());
            r.opt("[2]", keys.emplace_back());
            for (const auto& name : r.otherKeys()) {
                r.req(name, buses[name], {.min = 0, .max = 1});
            }
        }
    };
    write("sounds", "return {\n  'w', 'up',\n  volume = 0.5,\n  music = 1,\n  [\"ui.select\"] = 2,\n  effects = 0.25,\n}");
    const auto sounds_r = lua::read<Sounds>(*lua_.require("sounds"), "sounds");
    EXPECT_FALSE(sounds_r.has_value());
    EXPECT_EQ(takeErrors(), Errors{"sounds.lua:5: sounds[\"ui.select\"]: expected a number from 0 to 1, got 2"});
    std::ignore = lua_.reload(write("sounds", "return { 'w', 'up', volume = 0.5, music = 1, effects = 0.25 }"));
    const auto good_r = lua::read<Sounds>(*lua_.require("sounds"), "sounds");
    ASSERT_TRUE(good_r.has_value());
    EXPECT_EQ(good_r->buses, (std::map<std::string, f32>{{"music", 1.0F}, {"effects", 0.25F}}));
    EXPECT_EQ(good_r->keys, (std::vector<std::string>{"w", "up"}));
    EXPECT_TRUE(lua_.errors().empty());
}

/// A type with a form of its own: 5 or { 3, 6 }
TEST_F(TableReaderTest, TypesThatReadThemselves) {
    struct Range {
        f32 from = 0.0F;
        f32 to = 0.0F;

        static std::expected<Range, std::string> fromLua(const sol::object& v) {
            if (const auto number_r = lua::to<f32>(v)) {
                return Range{.from = *number_r, .to = *number_r};
            }
            const auto both_r = lua::to<vec2f>(v);
            return both_r ? std::expected<Range, std::string>{Range{.from = both_r->x, .to = both_r->y}}
                          : std::unexpected(fmt::format("expected a number or {{ from, to }}, got {}", lua::describe(v)));
        }
    };
    struct Rain {
        Range drops;
        std::vector<Range> wind;

        void read(lua::TableReader& r) {
            r.opt("drops", drops);
            r.opt("wind", wind);
        }
    };
    write("rain", "return {\n  drops = 5,\n  wind = { 1, { 2, 3 },\n    'strong' },\n}");
    const auto rain_r = lua::read<Rain>(*lua_.require("rain"), "rain");
    ASSERT_TRUE(rain_r.has_value());
    EXPECT_EQ(rain_r->drops.to, 5.0F);
    ASSERT_EQ(rain_r->wind.size(), 2U);
    EXPECT_EQ(rain_r->wind[1].to, 3.0F);
    EXPECT_EQ(takeErrors(), Errors{"rain.lua:4: rain.wind[3]: expected a number or { from, to }, got \"strong\""});
}

/// Something that has itself in it, or is so deep that reading it would use up the stack
TEST_F(TableReaderTest, TablesThatContainThemselves) {
    struct Node {
        std::vector<Node> children;
        std::map<std::string, Node> named;

        void read(lua::TableReader& r) {
            r.opt("children", children);
            r.opt("named", named);
        }
    };
    const std::string text = "this table contains itself, or there are too many tables inside of each other";
    write("list", "local t = {}\nt.children = { t }\nreturn t");
    EXPECT_TRUE(lua::read<Node>(*lua_.require("list"), "tree")->children.empty());
    EXPECT_EQ(takeErrors(), Errors{"list.lua:2: tree.children[1]: " + text});
    write("map", "local t = { named = {} }\nt.named.x = t\nreturn t");
    EXPECT_TRUE(lua::read<Node>(*lua_.require("map"), "tree")->named.empty());
    EXPECT_EQ(takeErrors(), Errors{"map.lua:2: tree.named.x: " + text});
    write("deep", "local t = {}\nfor i = 1, 10000 do t = { children = { t } } end\nreturn t");
    EXPECT_EQ(lua::read<Node>(*lua_.require("deep"), "tree")->children.size(), 1U);
    const auto errors = takeErrors();
    ASSERT_EQ(errors.size(), 1U);
    EXPECT_TRUE(errors[0].starts_with("deep.lua: tree.children[1].children[1]") && errors[0].ends_with(text)) << errors[0];
    EXPECT_LT(errors[0].size(), 1000U) << "Nobody reads a path with thousands of names";
}

TEST_F(TableReaderTest, KnowsRulesOfItsOwner) {
    const auto table = eval("{ min = 5, max = 1, note = 'free text' }");
    lua::TableReader r{table, "range"};
    int min = 0;
    int max = 0;
    r.req("min", min);
    r.req("max", max);
    r.allowOtherKeys();
    EXPECT_TRUE(r.has("note"));
    EXPECT_FALSE(r.has("step"));
    r.fail("max", "has to be larger than min");
    EXPECT_FALSE(r.finish());
    EXPECT_FALSE(r.usable_);
    EXPECT_EQ(takeErrors(), Errors{"range.max: has to be larger than min"});
}

TEST_F(TableReaderTest, SomethingThatIsNoTableHasOneMistake) {
    EXPECT_FALSE(lua::read<Weapon>(eval("'bow'"), "bow").has_value());
    EXPECT_EQ(takeErrors(), Errors{"bow: expected a table, got \"bow\""});
    EXPECT_FALSE(lua::read<Weapon>(sol::object{}, "bow").has_value());
}

TEST_F(TableReaderTest, ReadsListsWithAPlaceForEachValue) {
    struct Event {
        f32 time = 0.0F;
        std::string name;

        void read(lua::TableReader& r) {
            r.req("[1]", time, {.min = 0});
            r.req("[2]", name);
        }
    };
    write("events", "return {\n    { 0.5, 'hit' },\n    { 'hit', 0.5 },\n    { 1 },\n}");
    const auto events_r = lua::read<std::vector<Event>>(*lua_.require("events"));
    ASSERT_TRUE(events_r.has_value());
    EXPECT_EQ(events_r->at(0).time, 0.5F);
    EXPECT_EQ(events_r->at(0).name, "hit");
    EXPECT_EQ(takeErrors(), (Errors{
                                "events.lua:3: [2][1]: expected a number, got \"hit\"",
                                "events.lua:3: [2][2]: expected a text, got 0.5",
                                "events.lua:4: [3][2]: this key has to be there",
                            }));
}

TEST_F(TableReaderTest, AStructWithAMistakeKeepsItsDefault) {
    struct Bow {
        Attack main{.damage = 5, .delay = 2};
        void read(lua::TableReader& r) { r.opt("main", main); }
    };
    const auto bow = lua::read<Bow>(eval("{ main = { delay = 1 } }"), "bow").value_or(Bow{});  // The damage is missing.
    EXPECT_EQ(takeError(), "bow.main.damage: this key has to be there");
    EXPECT_EQ(bow.main.damage, 5);
    EXPECT_EQ(bow.main.delay, 2);
}

/// read() of a game may call a function, and that one may change the table.
TEST_F(TableReaderTest, AScriptChangesTheTableMeanwhile) {
    struct Thing {
        lua::Fn change;
        void read(lua::TableReader& r) {
            r.opt("change", change);
            std::ignore = change.call();
        }
    };
    const auto table = eval(R"((function()
        local things = {}
        local function change()
            for name in pairs(things) do things[name] = nil end
            for i = 1, 100 do things["new_" .. i] = {} end
        end
        for i = 1, 100 do things["old_" .. i] = { change = change } end
        return things
    end)())");
    const auto things_r = lua::read<std::map<std::string, Thing>>(table);
    ASSERT_TRUE(things_r.has_value());
    EXPECT_EQ(things_r->size(), 100U);
}
