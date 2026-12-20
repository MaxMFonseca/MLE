#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <span>
#include <vector>

#include "Glb.h"
#include "World.h"
#include "Zip.h"
#include "mle/cook/Build.h"
#include "mle/game/Crowd.h"
#include "mle/game/Paths.h"
#include "mle/game/SpatialGrid.h"
#include "mle/graph/Graph.h"
#include "mle/math/Heightfield.h"
#include "mle/utils/RNG.h"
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
TEST(Times, Heightfield) {
    RNG rng{1};
    // Hills of 14 units, and small bumps on them
    std::vector<f32> heights;
    for (int y = 0; y < 512; ++y) {
        for (int x = 0; x < 512; ++x) {
            heights.push_back((7.0F * std::sin(as<f32>(x) * 0.05F) * std::cos(as<f32>(y) * 0.04F)) + 7.0F + rng.rngf(0.0F, 0.1F));
        }
    }
    const Heightfield::CI ci{.origin = {-128.0F, -128.0F}, .cell = 0.5F, .size = {512, 512}};
    Heightfield ground;
    fmt::print("A field of 512x512: {:.2f} ms", timeOf(20, [&] { ground = Heightfield{ci, heights}; }));

    std::vector<vec2f> places;
    std::vector<Ray3f> cursors;
    std::vector<Ray3f> flat;
    for (int i = 0; i < 1'000; ++i) {
        const auto place = [&](f32 z) { return vec3f{places[as<usize>(i)] * 0.8F, z}; };
        places.emplace_back(rng.rngf(-128.0F, 128.0F), rng.rngf(-128.0F, 128.0F));
        cursors.push_back(Ray3f::fromTo(place(0.0F) + vec3f{0.0F, -8.0F, 35.0F}, place(0.0F) + vec3f{rng.rngf(-15.0F, 15.0F), rng.rngf(-8.0F, 8.0F), 0.0F}));
        flat.push_back(Ray3f::fromTo(place(14.05F), {rng.rngf(-128.0F, 128.0F), rng.rngf(-128.0F, 128.0F), 14.05F}));
    }
    f32 sum = 0.0F;
    const auto cast = [&](const std::vector<Ray3f>& rays) {
        return timeOf(20, [&] {
            for (const auto& ray : rays) {
                sum += ground.raycast(ray).value_or(0.0F);
            }
        });
    };
    fmt::print(", 1,000 rays of a cursor: {:.3f} ms, 1,000 flat rays along the hilltops: {:.3f} ms", cast(cursors), cast(flat));
    fmt::print(", 1,000 heights: {:.4f} ms, a crater of 20x20: {:.4f} ms\n",
               timeOf(20,
                      [&] {
                          for (const auto& p : places) {
                              sum += ground.height(p);
                          }
                      }),
               timeOf(20, [&] { ground.set({100, 100, 20, 20}, std::vector<f32>(400, -2.0F)); }));
    EXPECT_NE(sum, 0.0F);
}

TEST(Times, Crowd) {
    // The sides of 25 pillars
    std::vector<Wall> walls;
    for (int i = 0; i < 25; ++i) {
        const vec2f pos{(i % 5 * 8) - 17, (i / 5 * 8) - 17};
        const std::array corners{pos, pos + vec2f{2.0F, 0.0F}, pos + vec2f{2.0F, 2.0F}, pos + vec2f{0.0F, 2.0F}};
        for (usize k = 0; k < 4; ++k) {
            walls.push_back({.from = corners[k], .to = corners[(k + 1) % 4]});
        }
    }
    for (const u64 count : {500U, 2'000U}) {
        RNG rng{3};
        std::vector<CircleBody> bodies;
        bodies.reserve(count);
        for (u64 i = 0; i < count; ++i) {
            bodies.push_back({.id = i, .pos = {rng.rngf(-20.0F, 20.0F), rng.rngf(-20.0F, 20.0F)}, .radius = 0.4F});
        }
        const auto step = [&] {
            for (auto& b : bodies) {
                b.move = b.pos * (-0.05F / std::max(0.05F, glm::length(b.pos)));
            }
            separate(bodies, walls);
        };
        fmt::print("{} bodies that walk to one point: spread out {:.2f} ms", count, timeOf(10, step));
        for (int i = 0; i < 300; ++i) {
            step();
        }
        fmt::print(", in a heap {:.2f} ms", timeOf(20, step));
        for (auto& b : bodies) {
            b.pos = {5.0F, 5.0F};
        }
        fmt::print(", the first step when all start in the same place {:.1f} ms\n", timeOf(1, [&] { separate(bodies, walls); }));
    }
}

TEST(Times, CookAFolder) {
    const TempDir dir;
    constexpr int COUNT = 3000;
    for (int i = 0; i < COUNT; ++i) {
        const auto path = dir / fmt::format("res/set_{}/{}.png", i / 100, i);
        std::filesystem::create_directories(path.parent_path());
        const auto bytes = png({16, 16}, std::vector<vec4u8>(256, {i % 256, i / 256, 0, 255}));
        std::ofstream{path, std::ios::binary}.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
        std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - std::chrono::hours{1});
    }
    const ServiceScope<Jobs> jobs;
    const cook::BuildInfo info{.from = dir / "res", .to = dir / "cooked"};
    std::array<cook::BuildResult, 2> results;
    const auto all = timeOf(1, [&] { results[0] = cook::buildFolder(info); });
    const auto nothing = timeOf(5, [&] { results[1] = cook::buildFolder(info); });
    fmt::print("Cook {} small pictures: {:.0f} ms, and again when nothing has changed: {:.0f} ms\n", COUNT, all, nothing);
    EXPECT_EQ(results[0].cooked, as<usize>(COUNT));
    EXPECT_EQ(results[1].cooked, 0U);
}

namespace {
/// The passes of a whole game: shadows, surfaces, a depth pyramid, cascades, light, effects, bloom and a UI
void declareGame(Graph& g, Image& screen, Buffer& particles) {
    const vec2u size{1920, 1080};
    const auto target = [&](Literal name, Fmt format) { return g.image(name, {.format = format, .extent = size}); };
    const auto shadow = g.image("Shadow", {.format = Fmt::D32F, .extent = {2048, 2048}, .layers = 4});
    for (u32 i = 0; i < 4; ++i) {
        g.graphics("Shadow", i).depth(shadow.layer(i), Clear{});
    }
    const auto draws = g.buffer("Draws", 65'536);
    g.compute("Particles.Move").readWrite(g.import(particles));
    g.compute("Particles.Sort").readWrite(g.import(particles)).write(draws);

    const auto depth = target("Depth", Fmt::D32F);
    const auto albedo = target("Albedo", Fmt::RGBA8_SRGB);
    const auto normal = target("Normal", Fmt::A2B10G10R10);
    const auto glow = target("Glow", Fmt::R11G11B10F);
    g.graphics("Terrain").color(albedo, Clear{}).color(normal, Clear{}).color(glow, Clear{}).depth(depth, Clear{});
    g.graphics("Models").color(albedo, Keep{}).color(normal, Keep{}).color(glow, Keep{}).depth(depth, Keep{});
    g.graphics("Decals").depthRead(depth).color(albedo, Keep{}).color(normal, Keep{}).color(glow, Keep{});
    const auto hiz = g.image("HiZ", {.format = Fmt::RG32F, .extent = size / 4U, .mips = 9});
    for (u32 i = 0; i < 9; ++i) {
        g.compute("HiZ", i).sample(i == 0 ? depth : hiz.mip(i - 1)).write(hiz.mip(i));
    }
    const auto lit = g.history("Lit", {.format = Fmt::RGBA16F, .extent = size});
    const auto rays = g.image("RC.Rays", {.format = Fmt::RGBA16F, .extent = {960, 540}, .layers = 7});
    for (u32 c = 7; c-- > 0;) {
        g.compute("RC.Trace", c).sample(hiz).sample(glow).sample(lit.prev).write(rays.layer(c));
        if (c < 6) {
            g.compute("RC.Merge", c).sample(rays.layer(c + 1)).readWrite(rays.layer(c));
        }
    }
    g.graphics("Light").sample(albedo).sample(normal).sample(glow).sample(depth).sample(shadow).sample(rays.layer(0)).color(lit.cur, Clear{});
    g.graphics("Water").sample(hiz).depthRead(depth).color(lit.cur, Keep{});
    g.graphics("Particles").read(draws).read(g.import(particles)).depthRead(depth).color(lit.cur, Keep{});
    const auto bloom = g.image("Bloom", {.format = Fmt::R11G11B10F, .extent = size / 2U, .mips = 7});
    for (u32 i = 0; i < 7; ++i) {
        g.graphics("Bloom.Down", i).sample(i == 0 ? lit.cur : bloom.mip(i - 1)).color(bloom.mip(i), Discard{});
    }
    for (u32 i = 6; i-- > 0;) {
        g.graphics("Bloom.Up", i).sample(bloom.mip(i + 1)).color(bloom.mip(i), Keep{});
    }
    const auto window = g.import(screen);
    g.graphics("Composite").sample(lit.cur).sample(bloom.mip(0)).color(window, Discard{});
    for (u32 i = 0; i < 6; ++i) {
        const auto portrait = g.image("Portrait", {.format = Fmt::RGBA8, .extent = {256, 256}});
        g.graphics("Portrait", i).color(portrait, Clear{});
        g.graphics("UI", i).sample(portrait).color(window, Keep{});
    }
}
}  // namespace

TEST(Times, PlanOfAGame) {
    const ImageHnd screen{new Image(ImageCI{.name = "Window", .format = Fmt::BGRA8_SRGB, .extent = {1920, 1080}})};
    const BufferHnd particles{new Buffer(BufferCI{.name = "Particles", .size = 1'000'000})};
    GpuFrame frame;
    GraphCache cache;
    const auto declare = timeOf(200, [&] {
        Graph g{frame, cache};
        declareGame(g, *screen, *particles);
    });
    Graph g{frame, cache};
    declareGame(g, *screen, *particles);
    const auto plan = timeOf(200, [&] { cache.plan_.build(cache.desc_); });
    std::string mistakes;
    const auto check = timeOf(200, [&] { mistakes = cache.checker_.check(cache.desc_, cache.plan_); });
    EXPECT_EQ(mistakes, "");
    fmt::print("A graph with {} passes and {} parts of images: {:.4f} ms to declare, {:.4f} ms to plan {} barriers, {:.4f} ms to check them\n",
               cache.desc_.passes.size(), cache.desc_.parts, declare, plan, cache.plan_.barriers_.size(), check);
}

TEST(Times, WaysAroundHouses) {
    RNG rng{6};
    PathGrid grid{{0, 0}, {60, 60}, 1.0F};
    for (int i = 0; i < 90; ++i) {  // Houses of 3 x 3 cells
        const vec2i corner{as<int>(rng.rngf(0.0F, 57.0F)), as<int>(rng.rngf(0.0F, 57.0F))};
        for (int k = 0; k < 9; ++k) {
            grid.block(corner + vec2i{k % 3, k / 3});
        }
    }
    std::vector<vec2f> way;
    vec2f last{0.5F};
    for (const std::string_view what : {"first", "later"}) {
        const Stopwatch time;
        u32 found = 0;
        for (int i = 0; i < 200; ++i) {
            if (grid.find({rng.rngf(0.0F, 60.0F), rng.rngf(0.0F, 60.0F)}, {rng.rngf(0.0F, 60.0F), rng.rngf(0.0F, 60.0F)}, 0.4F, way)) {
                ++found;
                last = way.back();
            }
        }
        fmt::print("200 ways over 60 x 60 cells, {}: {:.2f} ms, {} found\n", what, time.elapsedMSFloat(), found);
    }
    PathFlow flow;
    const Stopwatch time;
    grid.flowTo(last, 0.4F, flow);
    fmt::print("a flow over all of them: {:.2f} ms, {} cells\n", time.elapsedMSFloat(),
               flow.costs_.size() - as<usize>(std::ranges::count(flow.costs_, max<u32>())));
}
