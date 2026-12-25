#include <algorithm>
#include <limits>

#include "World.h"
#include "Zip.h"
#include "mle/utils/Stopwatch.h"

// They print times and check none, because every computer is different and often busy.

namespace {
/// The shortest of several tries, in milliseconds
f32 timeOf(int tries, const auto& work) {
    f32 best = std::numeric_limits<f32>::max();
    for (int i = 0; i < tries; ++i) {
        const Stopwatch time;
        work();
        best = std::min(best, time.elapsedMSFloat());
    }
    return best;
}

std::string weapon(int i, int damage) {
    return fmt::format(R"lua(Data.weapon.w{} = {{
	damage = {},
	model = {{ path = "models/f0.glb", scale = 1 }},
	skills = {{ "a", "b" }},
	attacks = {{ {{ damage = 1, radius = 2 }}, {{ damage = 2, radius = 3 }} }},
}}
)lua",
                       i, damage);
}

/// 1,000 files, 300 of them weapons, and 20 mods with 10 files each, half of them zip files
void makeGame(World& w) {
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    for (int i = 0; i < 300; ++i) {
        w.write(fmt::format("game/weapons/w{}.lua", i), weapon(i, i));
    }
    for (int i = 0; i < 699; ++i) {
        w.write(fmt::format("game/models/set_{}/f{}.glb", i / 60, i), "x");
    }
    for (int m = 0; m < 20; ++m) {
        const auto id = fmt::format("mod_{}", m);
        std::vector<Zip::File> files{
            {.name = "mod.txt", .content = fmt::format("id = {}\nversion = 1.{}\n{}", id, m, m % 5 == 4 ? fmt::format("needs = mod_{}\n", m - 1) : "")}};
        for (int i = 0; i < 3; ++i) {
            const int other = (m * 7 + i) % 300;
            files.push_back(
                {.name = fmt::format("weapons/w{}.patch.lua", other), .content = fmt::format("local w = Data.weapon.w{}\nw.damage = w.damage + 1\n", other)});
            files.push_back({.name = fmt::format("weapons/{}_{}.lua", id, i), .content = fmt::format("Data.weapon.{}_{} = {{ damage = {} }}\n", id, i, i)});
            files.push_back({.name = fmt::format("models/{}_{}.glb", id, i), .content = "y"});
        }
        if (m % 2 == 0) {
            w.write(fmt::format("user/mods/{}.zip", id), Zip{files}.bytes);
        } else {
            for (const auto& file : files) {
                w.write(fmt::format("user/mods/{}/{}", id, file.name), file.content);
            }
        }
    }
}
}  // namespace

TEST(Times, StartAndLiveReload) {
    World w;
    makeGame(w);
    std::filesystem::create_directories(w.dir / "empty");
    const auto start_core = [&](const char* game, const char* user) {
        return timeOf(5, [&] {
            const Core core{Core::CI{.user_dir = w.dir / user, .version = "1.4", .layers = {{.name = "game", .path = w.dir / game, .watched = true}}}};
        });
    };
    const auto with_files = start_core("game", "user");
    const auto without = start_core("empty", "empty");
    fmt::print("Start with 1,000 files and 20 mods: {:.1f} ms, {:.1f} ms of them for files and mods\n", with_files, with_files - without);

    w.start();
    ASSERT_GE(Files::i().list({}).size(), 1'000U);
    ASSERT_EQ(w.problems(), "");
    fmt::print("All data, 420 Lua files, the first time: {:.1f} ms\n", timeOf(1, [&] { ASSERT_TRUE(w.lua->require("data").has_value()); }));
    ASSERT_EQ(w.errors(), "");
    // Without a look at the disk, as it is in almost every frame.
    fmt::print("One frame without a change: {:.4f} ms\n", timeOf(100, [] {
                   Files::i().watch_->next = std::chrono::steady_clock::time_point::max();
                   std::ignore = Files::i().takeChanged();
               }));
    fmt::print("One look at the disk, in a job: {:.1f} ms\n", timeOf(5, [] { Files::i().watch_->look(Files::i().layers(), *Files::i().tree()); }));
    fmt::print("find(): {:.5f} ms, read(): {:.4f} ms\n", timeOf(100, [] { std::ignore = Files::i().find("weapons/w12.lua"); }),
               timeOf(100, [] { std::ignore = Files::i().read("weapons/w12.lua"); }));

    // Like a "git checkout" of another branch
    for (int i = 0; i < 200; ++i) {
        w.write(fmt::format("game/weapons/w{}.lua", i), weapon(i, i + 10'000));
    }
    std::vector<std::string> changed;
    f32 longest = 0;
    for (int i = 0; i < 3; ++i) {
        Files::i().watch_->next = {};
        longest = std::max(longest, timeOf(1, [&] { std::ranges::copy(Files::i().takeChanged(), std::back_inserter(changed)); }));
        Jobs::i().wait(Files::i().job_);
    }
    ASSERT_EQ(changed.size(), 200U);
    const auto all_data = timeOf(1, [&] { w.lua->reload(changed); });
    fmt::print("200 files have changed at once: {:.2f} ms to take them, {:.1f} ms until Lua has all data again\n", longest, all_data);
    EXPECT_EQ(w.eval("require(\"data\").weapon.w199.damage"), "10199");
    EXPECT_EQ(w.errors(), "");
}

/// Every movement makes new vectors, 4,000 in each update. Even without any time for the collector the memory stays small.
TEST(Times, GarbageOfManyMovingThings) {
    World w;
    w.start();
    ASSERT_TRUE(w.lua->run("Things = {} for i = 1, 2000 do Things[i] = { pos = Vec2f(i, i), vel = Vec2f(1, 2) } end").has_value());
    const lua::Fn update{*w.lua->run("function() for _, thing in ipairs(Things) do thing.pos = thing.pos + thing.vel * 0.016 end end")};
    const usize start = w.lua->heapSize();
    for (const auto budget : {0us, 300us}) {
        usize largest = 0;
        f32 longest = 0;
        const Stopwatch time;
        for (int i = 0; i < 1'000; ++i) {
            ASSERT_TRUE(update.call().has_value());
            longest = std::max(longest, timeOf(1, [&] { w.lua->collectGarbage(budget); }));
            largest = std::max(largest, w.lua->heapSize());
        }
        fmt::print("Garbage of 1,000 updates with a budget of {} us: {:.2f} ms for each, {:.2f} ms for the longest collection, {} KB grow to {} KB\n",
                   budget.count(), time.elapsedMSFloat() / 1'000, longest, start / 1024, largest / 1024);
        EXPECT_LT(largest, 4 * start);
    }
}
