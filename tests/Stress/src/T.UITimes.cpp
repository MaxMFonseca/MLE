#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <sol/sol.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "Unit/src/ui/UITest.h"
#include "mle/lua/TableWriter.h"
#include "mle/ui/UI.h"
#include "mle/utils/Stopwatch.h"
#include "mle/utils/Types.h"

// They print times and check none, because every computer is different and often busy.

namespace {
struct Skill {
    u32 id = 0;
    f32 waits = 0.0F;
};

struct Item {
    std::string id;
    std::string name;
    u32 count = 0;
};

class UITimes : public GameUITest {
  protected:
    std::vector<Item> items_{500};
    u32 round_ = 0;  // Another number each time

    void SetUp() override {
        GameUITest::SetUp();
        for (usize i = 0; i < items_.size(); ++i) {
            items_[i] = {.id = fmt::format("item{}", i), .name = fmt::format("Item {}", i), .count = as<u32>(i % 90)};
        }
        startGame();
        std::ignore = UI::i().check_.set(false);
        data("hud");
        setItems();
        test_->open("ui/game/hud");
    }

    static void update() { UI::i().update(1.0F / 60.0F); }

    static void setHealth(u32 value) {
        UI::i().set("health", [&](lua::TableWriter& w) {
            w.put("value", value);
            w.put("max", 120);
            w.put("overheal", 12);
            w.put("regen", 2.5F);
            w.put("hits", 3);
        });
    }
    void setSkills() const {
        std::array<Skill, 6> skills{};
        for (u32 i = 0; i < skills.size(); ++i) {
            skills[i] = {.id = i, .waits = as<f32>((round_ + i * 60) % 480) / 480.0F};
        }
        UI::i().set("skills", skills, [](lua::TableWriter& w, const Skill& skill) {
            w.put("id", skill.id);
            w.put("name", "Fireball");
            w.put("description", "Throws a ball.");
            w.put("icon", "icons/skills/fireball.png");
            w.put("seconds", as<u32>(skill.waits * 8.0F) + 1);
            w.put("waits", skill.waits);
            w.put("charges", 0);
            w.put("max_charges", skill.id == 0 ? 2 : 1);
            w.put("action", "game.skill_1");
        });
    }
    void setItems() {
        UI::i().set("items", items_, [](lua::TableWriter& w, const Item& item) {
            w.put("id", item.id);
            w.put("name", item.name);
            w.put("icon", "icons/skills/fireball.png");
            w.put("count", item.count);
        });
    }
    /// Every fifth one gets another number.
    void changeItems() {
        ++round_;
        for (usize i = 0; i < items_.size(); i += 5) {
            items_[i].count = as<u32>(i + round_) % 90;
        }
    }

    /// Prints how long `work` takes, and what it leaves for the garbage collector of Lua. `prepare` runs before it each time and does not count.
    void measure(std::string_view what, int tries, const auto& prepare, const auto& work) {
        std::vector<f32> times;
        usize garbage = 0;
        for (int i = 0; i < tries; ++i) {
            prepare();
            test_->lua().collectGarbage(std::chrono::seconds{1});
            lua_gc(test_->lua().state(), LUA_GCSTOP, 0);
            const usize before = test_->lua().heapSize();
            const Stopwatch time;
            work();
            times.push_back(time.elapsedMSFloat() * 1000.0F);
            garbage += test_->lua().heapSize() - before;
        }
        std::ranges::sort(times);
        fmt::print("{:<64} {:>8.2f} us, at best {:>8.2f} us, {:>7.1f} KB\n", what, times[times.size() / 2], times.front(), as<f64>(garbage) / tries / 1024.0);
    }
    void measure(std::string_view what, int tries, const auto& work) {
        measure(what, tries, [] {}, work);
    }
};
}  // namespace

TEST_F(UITimes, SettingData) {
    constexpr u32 COUNT = 1000;
    const auto many = [](const auto& work) {
        return [&work] {
            for (u32 i = 0; i < COUNT; ++i) {
                work(i);
            }
        };
    };
    const auto same = [](u32 /*i*/) { setHealth(5); };
    const auto other = [](u32 i) { setHealth(i % 100); };
    measure("1000 x set() of a table with 5 values, the same", 100, many(same));
    measure("1000 x set() of a table with 5 values, another one", 100, many(other));
    measure("set() of a list with 500 rows, the same", 300, [this] { setItems(); });
    measure("set() of a list with 500 rows, 100 are others", 300, [this] { changeItems(); }, [this] { setItems(); });
}

TEST_F(UITimes, TheHud) {
    fmt::print("{} elements\n", UI::i().tree_.count());
    measure("nothing changes", 1000, update);
    measure("health changes", 1000, [this] { setHealth(++round_ % 100); }, update);
    measure(
        "health and six cooldowns change", 1000,
        [this] {
            setHealth(++round_ % 100);
            setSkills();
        },
        update);
}

TEST_F(UITimes, ALargePage) {
    for (const auto* page : {"bench/rows", "bench/page"}) {
        fmt::print("{}\n", page);
        const auto close = [&] {
            test_->screens_.erase(page);
            update();
        };
        measure("opening it", 50, close, [&] {
            test_->screens_[page] = UI::i().open(page);
            update();
        });
        fmt::print("{} elements\n", UI::i().tree_.count());
        measure("nothing changes", 300, update);
        measure("health changes in the HUD", 300, [this] { setHealth(++round_ % 100); }, update);
        measure(
            "100 of 500 rows change", 200, [this] { changeItems(); },
            [this] {
                setItems();
                update();
            });
        measure(
            "another size of the window", 50, [this] { ++round_; },
            [this] {
                UI::i().resize({1920, 1080 + round_ % 2}, 1.0F);
                update();
            });
        measure("everything runs again, as after a reload", 50, [] { UI::i().runAll(); });
        measure("ui.check", 50, [] { std::ignore = UI::i().core_->call("check"); });
        measure("misfits", 50, [this] { std::ignore = test_->misfits(); });
        close();
    }
}

TEST_F(UITimes, AListThatChanges) {
    test_->open("bench/rows");
    const auto show = [this] {
        setItems();
        update();
    };
    measure("one row changes", 100, [this] { items_[7].count = ++round_ % 90; }, show);
    measure("the first one goes and comes back at the end", 100, [this] { std::ranges::rotate(items_, items_.begin() + 1); }, show);
    measure(
        "one is new in the middle", 100, [this] { items_.insert(items_.begin() + 100, {.id = fmt::format("new{}", ++round_), .name = "New", .count = 1}); },
        show);
    measure("it is sorted the other way round", 100, [this] { std::ranges::reverse(items_); }, show);
    data("collection");
    measure(
        "opening a collection with 500 rows", 50,
        [this] {
            test_->screens_.clear();
            update();
        },
        [this] {
            test_->screens_["test/collection"] = UI::i().open("test/collection");
            update();
        });
    EXPECT_EQ(messages(), "");
}
