#include <limits>
#include <optional>

#include "LuaTest.h"
#include "mle/core/Allocations.h"
#include "mle/lua/TableWriter.h"

namespace {
enum class Element : u8 { FIRE, COLD_AND_WET_AND_WINDY };

struct Item {
    int id = 0;
    std::string name;
    std::vector<int> values;
};
void writeItem(lua::TableWriter& w, const Item& item) {
    w.put("id", item.id);
    w.put("name", item.name);
    w.put("values", item.values);
}

/// Writes like a game in every update. In Lua, `new` is what it has got the last time, and `old` what it had before that.
class TableWriterTest : public LuaTest {
  protected:
    void SetUp() override {
        LuaTest::SetUp();
        record_ = std::make_unique<lua::Record>(state());
    }

    template <typename... Args>
    bool set(Args&&... args) {
        if (!record_->set(std::forward<Args>(args)...)) {
            return false;
        }
        record_->push();
        const sol::object value{state(), -1};
        lua_pop(state(), 1);
        lua_.setGlobal("old", lua_.getGlobal("new"));
        lua_.setGlobal("new", value);
        return true;
    }
    [[nodiscard]] lua_State* state() { return lua_.createTable().lua_state(); }

    std::unique_ptr<lua::Record> record_;
};
}  // namespace

TEST_F(TableWriterTest, WritesEveryKindOfValue) {
    const std::optional<int> nothing;
    EXPECT_TRUE(set([&](lua::TableWriter& w) {
        w.put("number", 1.5F);
        w.put("count", usize{3});
        w.put("yes", true);
        w.put("text", "a \"quoted\" one");
        w.put("name", std::string{"Bow"});
        w.put("element", Element::FIRE);
        w.put("nothing", nothing);
        w.put("something", std::optional<int>{4});
        w.put("place", vec3f{1, 2, 3});
        w.put("list", std::vector<std::string>{"a", "b"});
        w.put("places", std::vector<vec2f>{{1, 2}, {3, 4}});
        w.put("cost", [](lua::TableWriter& c) { c.put("gold", 5); });
        w.put("items", std::vector<Item>{{1, "Bow", {7, 8}}}, writeItem);
    }));
    EXPECT_EQ(lua::toString(lua_.getGlobal("new")),
              "{\n    cost = { gold = 5 },\n    count = 3,\n    element = \"fire\",\n    items = { { id = 1, name = \"Bow\", values = { 7, 8 } } },\n"
              "    list = { \"a\", \"b\" },\n    name = \"Bow\",\n    nothing = false,\n    number = 1.5,\n    place = { 1, 2, 3 },\n"
              "    places = { { 1, 2 }, { 3, 4 } },\n    something = 4,\n    text = \"a \\\"quoted\\\" one\",\n    yes = true,\n}");

    EXPECT_TRUE(set(12));
    EXPECT_EQ(eval<int>("new"), 12);
    EXPECT_TRUE(set(Element::COLD_AND_WET_AND_WINDY));
    EXPECT_EQ(eval<std::string>("new"), "cold_and_wet_and_windy");
    EXPECT_TRUE(set(std::vector<int>{}));
    EXPECT_EQ(eval<int>("#new"), 0);
}

TEST_F(TableWriterTest, OnlyWhatIsDifferentIsANewTable) {
    const auto write = [&](int gold, int fire) {
        return set([&](lua::TableWriter& w) {
            w.put("cost", [&](lua::TableWriter& c) { c.put("gold", gold); });
            w.put("damage", [&](lua::TableWriter& d) {
                d.put("fire", fire);
                d.put("range", [](lua::TableWriter& r) { r.put("max", 3); });
            });
        });
    };
    EXPECT_TRUE(write(5, 1));
    EXPECT_FALSE(write(5, 1));
    EXPECT_TRUE(write(5, 2));
    EXPECT_TRUE(eval<bool>("new ~= old and new.cost == old.cost and new.damage ~= old.damage and new.damage.range == old.damage.range"));
    EXPECT_EQ(eval<int>("old.damage.fire"), 1) << "whoever has the old table sees what was true then";
    EXPECT_EQ(eval<int>("new.damage.fire"), 2);
}

TEST_F(TableWriterTest, SeesEveryDifference) {
    const auto write = [&](bool more, auto value) {
        return set([&](lua::TableWriter& w) {
            w.put("a", value);
            if (more) {
                w.put("b", 1);
            }
        });
    };
    write(false, 1);
    EXPECT_TRUE(write(true, 1)) << "a key more";
    EXPECT_TRUE(write(false, 1)) << "a key less";
    EXPECT_FALSE(eval<bool>("rawget(new, 'b') ~= nil"));
    EXPECT_TRUE(write(false, "1")) << "the same as a text";
    EXPECT_TRUE(write(false, true));
    EXPECT_TRUE(write(false, std::vector<int>{}));
    EXPECT_TRUE(write(false, [](lua::TableWriter& /*w*/) {}));
    EXPECT_FALSE(write(false, [](lua::TableWriter& /*w*/) {}));
    EXPECT_TRUE(set([](lua::TableWriter& w) { w.put("other", 1); })) << "another name";

    set(std::vector<int>{1, 2, 3});
    EXPECT_TRUE(set(std::vector<int>{1, 2}));
    EXPECT_EQ(eval<int>("#new"), 2);
    EXPECT_TRUE(set(std::vector<int>{2, 1}));
}

TEST_F(TableWriterTest, ABrokenNumberIsTheSameAsItself) {
    EXPECT_TRUE(set(std::numeric_limits<f32>::quiet_NaN()));
    EXPECT_FALSE(set(std::numeric_limits<f32>::quiet_NaN()));
    EXPECT_TRUE(set(1.0F));
}

TEST_F(TableWriterTest, ARowThatHasMovedKeepsItsTable) {
    const Item bow{1, "Bow", {1}};
    const Item axe{2, "Axe", {2}};
    const Item rod{3, "Rod", {3}};
    set(std::vector<Item>{bow, axe, rod}, writeItem);
    EXPECT_FALSE(set(std::vector<Item>{bow, axe, rod}, writeItem));

    EXPECT_TRUE(set(std::vector<Item>{rod, bow, axe}, writeItem));
    EXPECT_TRUE(eval<bool>("new[1] == old[3] and new[2] == old[1] and new[3] == old[2]")) << "sorted";
    EXPECT_TRUE(set(std::vector<Item>{rod, {4, "Bag", {}}, bow, axe}, writeItem));
    EXPECT_TRUE(eval<bool>("new[1] == old[1] and new[2].name == 'Bag' and new[3] == old[2] and new[4] == old[3]")) << "one more";
    EXPECT_TRUE(set(std::vector<Item>{{4, "Bag", {}}, {1, "Long Bow", {1}}, axe}, writeItem));
    EXPECT_TRUE(eval<bool>("new[1] == old[2] and new[2] ~= old[3] and new[2].name == 'Long Bow' and new[2].values == old[3].values and new[3] == old[4]"))
        << "one less, and another one has a new name";
    EXPECT_EQ(eval<int>("#new"), 3);
    EXPECT_FALSE(set(std::vector<Item>{{4, "Bag", {}}, {1, "Long Bow", {1}}, axe}, writeItem));
}

TEST_F(TableWriterTest, RowsWithTheSameIdDoNotShareATable) {
    set(std::vector<Item>{{1, "a", {}}, {1, "b", {}}, {2, "c", {}}}, writeItem);
    EXPECT_TRUE(set(std::vector<Item>{{2, "c", {}}, {1, "a", {}}, {1, "b", {}}}, writeItem));
    EXPECT_EQ(eval<std::string>("new[1].name .. new[2].name .. new[3].name"), "cab");
    EXPECT_FALSE(set(std::vector<Item>{{2, "c", {}}, {1, "a", {}}, {1, "b", {}}}, writeItem));
}

TEST_F(TableWriterTest, ANameThatWasNeverWrittenIsAMistake) {
    set([](lua::TableWriter& w) {
        w.put("name", "Boss");
        w.put("max", 100);
    });
    write("boss", "return function() return new.nme end");
    const lua::Fn read{*lua_.require("boss")};
    EXPECT_FALSE(read.call().has_value());
    EXPECT_EQ(takeError(), "boss.lua:1: there is no \"nme\" here, C++ only wrote: max, name");
    EXPECT_TRUE(eval<bool>("new[1] == nil and #new == 0")) << "so that a list can be asked how long it is";
}

TEST_F(TableWriterTest, TheSameValuesNeedNoMemory) {
    const std::vector<Item> items{{1, "A name that is too long for the place in a std::string", {1, 2, 3}}, {2, "Axe", {}}};
    const auto write = [&](lua::TableWriter& w) {
        w.put("items", items, writeItem);
        w.put("element", Element::COLD_AND_WET_AND_WINDY);
        w.put("place", vec2f{1, 2});
    };
    EXPECT_TRUE(set(write));
    const u32 before = threadAllocations();
    const auto heap = lua_.heapSize();
    EXPECT_FALSE(set(write));
    EXPECT_EQ(threadAllocations() - before, 0U);
    EXPECT_EQ(lua_.heapSize(), heap);
}
