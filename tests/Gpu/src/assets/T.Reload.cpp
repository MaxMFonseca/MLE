#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>
#include <thread>

#include "AssetsTest.h"
#include "mle/core/Paths.h"
#include "mle/core/Words.h"
#include "mle/utils/Stopwatch.h"
#ifdef __linux__
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {
class ReloadTest : public AssetsTest {
  protected:
    ReloadTest() { std::filesystem::remove_all(kept()); }

    static Path kept() { return Paths::i().user() / "cooked"; }
    static usize keptFiles() {
        return as<usize>(std::ranges::count(unwrap(getEntriesInDirectory(kept())), Words::COOKED, [](const Path& path) { return path.extension(); }));
    }

    /// Draws until everything has settled. In each frame there is one of the two colors, and the new one never goes again.
    template <typename T>
    static void expectSwitch(const T& asset, vec4u8 from, vec4u8 to) {
        bool is_new = false;
        const auto look = [&] {
            const auto color = colorOf(asset);
            EXPECT_TRUE(isLike(color, to) || (!is_new && isLike(color, from))) << fmt::format("{}", Color{vec4u{color}});
            is_new = is_new || isLike(color, to);
        };
        for (int i = 0; i < 3; ++i) {
            look();
        }
        settle();
        look();
        EXPECT_TRUE(is_new);
        EXPECT_TRUE(asset.ready());
    }
    template <typename T>
    static void expectStays(const T& asset, vec4u8 color) {
        expectSwitch(asset, color, color);
    }
};
}  // namespace

// An artist saves again and again, and breaks something on the way.
TEST_F(ReloadTest, APictureChangesWhileItIsDrawn) {
    writeRaw("sign.png", RED);
    tell();
    auto& assets = Assets::i();
    const auto sign = assets.texture("sign.png");
    settle();
    EXPECT_TRUE(isLike(colorOf(sign), RED));
    const auto* const before = sign.get();

    writeRaw("sign.png", GREEN, {16, 32});
    tell();
    expectSwitch(sign, RED, GREEN);
    EXPECT_EQ(sign->size(), vec2u(16, 32));
    EXPECT_EQ(before->size(), vec2u(16)) << "Somebody may still have asked the old one.";
    EXPECT_EQ(assets.on_card_.size(), 1U);
    {
        const Log log;
        files_.write("sign.png", "This is no picture.");
        tell();
        expectStays(sign, GREEN);
        EXPECT_EQ(count(log.text(), "mods/bob/sign.png "), 1U) << log.text();
    }
    {
        const Log log;
        files_.remove("sign.png");
        tell();
        expectStays(sign, GREEN);
        EXPECT_EQ(count(log.text(), R"(there is no file "sign.png")"), 1U) << log.text();
    }
    writeRaw("sign.png", BLUE);
    tell();
    expectSwitch(sign, GREEN, BLUE);
}

// The same with what the build of a game makes: a source and its cooked file
TEST_F(ReloadTest, ACookedFileIsOldWhenItsSourceIsNewer) {
    const auto write_both = [&](vec4u8 color) {
        writeRaw("sign.png", color);
        write("sign.png", Sources{.files = {{"sign.png", png({16, 16}, std::vector<vec4u8>(256, color))}}});
        tell();
    };
    write_both(RED);
    const auto sign = Assets::i().texture("sign.png");
    settle();
    EXPECT_FALSE(std::filesystem::exists(kept())) << "Nothing was old.";

    writeRaw("sign.png", GREEN);
    tell();
    expectSwitch(sign, RED, GREEN);
    EXPECT_EQ(keptFiles(), 1U);
    write_both(GREEN);  // The build is ready too, which changes nothing.
    expectStays(sign, GREEN);
    write_both(BLUE);
    expectSwitch(sign, GREEN, BLUE);
    EXPECT_EQ(keptFiles(), 1U);
    writeRaw("sign.png", RED);  // Somebody has copied an old file, so its time is older than that of the cooked one.
    write("sign.png", Sources{.files = {{"sign.png", png({16, 16}, std::vector<vec4u8>(256, BLUE))}}});
    tell();
    expectSwitch(sign, BLUE, RED);
    write_both(BLUE);
    settle();
    EXPECT_EQ(keptFiles(), 2U);

    // At the next start: a source that has only a newer time, and one that is really newer. The old one is used until the new one is there.
    writeRaw("sign.png", BLUE);
    tell();
    assets_.reset();
    assets_.emplace();
    {
        const auto same = Assets::i().texture("sign.png");
        settle();
        EXPECT_TRUE(isLike(colorOf(same), BLUE));
        EXPECT_EQ(keptFiles(), 2U);
    }
    writeRaw("sign.png", RED);
    tell();
    assets_.reset();
    assets_.emplace();
    const auto newer = Assets::i().texture("sign.png");
    std::vector<vec4u8> colors;
    while (colors.empty() || !isLike(colors.back(), RED)) {
        colors.push_back(colorOf(newer));
    }
    EXPECT_TRUE(std::ranges::any_of(colors, [](vec4u8 color) { return isLike(color, BLUE); }));

    // A broken source, although nobody has loaded a good one before.
    files_.write("sign.png", "Broken");
    write("sign.png", Sources{.files = {{"sign.png", png({16, 16}, std::vector<vec4u8>(256, GREEN))}}});
    files_.write("sign.png", "Broken");
    tell();
    assets_.reset();
    assets_.emplace();
    const Log log;
    const auto broken = Assets::i().texture("sign.png");
    settle();
    EXPECT_TRUE(isLike(colorOf(broken), GREEN));
    EXPECT_EQ(count(log.text(), "sign.png"), 1U) << log.text();
    const std::vector<std::string> names{"sign.png"};
    const auto facts = Assets::i().prepare(names);
    waitForJobs();
    EXPECT_TRUE(facts.failed().empty()) << "Whoever asks later gets the old one too.";
}

TEST_F(ReloadTest, AMaterialChangesWithEverythingItComesFrom) {
    writeModel("orc.glb", orc());
    writePicture("skin.png", RED);
    files_.write("materials/base.lua", R"(return { base_color = "skin.png", metallic = 0.25 })");
    files_.write("materials/red.lua", "return { 1 }");
    files_.write("materials/boss.lua", R"(return { from = "materials/base", roughness = 0.5 })");
    tell();
    auto& assets = Assets::i();
    const auto boss = assets.material("materials/boss");
    settle();
    EXPECT_EQ(colorOf(boss), RED);
    const u32 index = boss->index();
    const auto change = [&](const std::string& file, const std::string& code) {
        files_.write(file, code);
        tell();
    };

    writePicture("skin.png", GREEN);
    tell();
    expectSwitch(boss, RED, GREEN);
    change("materials/base.lua", R"(return { tint = "#0000FF", metallic = 0.75 })");
    expectSwitch(boss, GREEN, BLUE);
    EXPECT_EQ(seen(boss).metallic, 0.75F);
    EXPECT_EQ(boss->index(), index) << "So the scene does not have to look for it again.";

    // Broken, gone, and repaired: the material itself, and the one below it
    for (const std::string file : {"materials/boss.lua", "materials/base.lua"}) {
        for (const bool is_gone : {true, false}) {
            const Log log;
            if (is_gone) {
                files_.remove(file);
                tell();
            } else {
                change(file, "return { tint = ");
            }
            expectStays(boss, BLUE);
            EXPECT_NE(withoutDebug(log.text()), "") << file;
        }
        change(file, R"(return { tint = "#FF0000" })");
        expectSwitch(boss, BLUE, RED);
        change("materials/boss.lua", R"(return { from = "materials/base", roughness = 0.5 })");
        settle();
        change("materials/base.lua", R"(return { tint = "#0000FF" })");
        settle();
        EXPECT_EQ(colorOf(boss), BLUE);
    }
    // One with a mistake uses a file only from then on. Its repair counts too.
    change("materials/boss.lua", R"(return { from = "materials/new" })");
    expectStays(boss, BLUE);
    change("materials/new.lua", R"(return { tint = "#00FF00" })");
    expectSwitch(boss, BLUE, GREEN);
    change("materials/boss.lua", R"(return { from = "orc.glb#Skni" })");
    settle();
    writeModel("orc.glb", [] {
        auto glb = orc();
        glb.addMaterial(R"("name":"Skni","pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1]})");
        return glb;
    }());
    tell();
    settle();
    EXPECT_EQ(colorOf(boss), RED);

    // A surface
    files_.write("surfaces/wisp.glsl", "");
    files_.write("surfaces/wisp.lua", R"(return { shader = "surfaces/wisp.glsl", parameters = { a = { type = "number", default = 1 } } })");
    change("materials/boss.lua", R"(return { surface = "surfaces/wisp" })");
    settle();
    EXPECT_EQ(boss->look().surface->parameters.size(), 1U);
    change("surfaces/wisp.lua", R"(return { shader = "surfaces/wisp.glsl", parameters = {} })");
    settle();
    EXPECT_TRUE(boss->look().surface->parameters.empty());
}

// Somebody exports the model again, with less in it. Whoever has the old facts can go on with them.
TEST_F(ReloadTest, AModelLosesSomeOfItsParts) {
    auto glb = orc();
    glb.addNode(R"("name":"Second","mesh":0,"skin":0)");
    writeModel("orc.glb", glb);
    tell();
    auto& assets = Assets::i();
    const auto first = assets.model("orc.glb#Orc");
    const auto second = assets.model("orc.glb#Second");
    const auto clip = assets.clip("orc.glb#Bow");
    const auto skin = assets.material("orc.glb#Skin");
    settle();
    ASSERT_TRUE(first.ready() && second.ready() && clip.ready() && skin.ready());
    const auto* const old_model = second.get();
    const auto* const old_clip = clip.get();
    std::vector<cook::Transform> pose(3);
    old_clip->sample(0.3F, pose);
    const auto turn = pose[2].rotation;

    // One square without a skeleton, a clip or a material
    Glb less;
    less.addMesh({Glb::primitive({{"POSITION", less.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}})}})});
    less.addNode(R"("name":"Orc","mesh":0)");
    {
        const Log log;
        writeModel("orc.glb", less);
        tell();
        settle();
        for (const auto* const message : {R"(there is no mesh "Second")", R"(there is no clip "Bow")", R"(there is no material "Skin")"}) {
            EXPECT_EQ(count(log.text(), message), 1U) << log.text();
        }
    }
    EXPECT_TRUE(first.ready());
    EXPECT_EQ(first->skeleton(), nullptr);
    EXPECT_EQ(second.state(), AssetState::FAILED);
    EXPECT_EQ(second->bounds().size(), vec3f(1));
    EXPECT_EQ(clip.state(), AssetState::FAILED);
    EXPECT_EQ(clip->duration(), 1.0F);
    EXPECT_EQ(colorOf(skin), MAGENTA);
    EXPECT_EQ(old_model->skeleton()->joints.size(), 3U);
    old_clip->sample(0.3F, pose);
    EXPECT_EQ(pose[2].rotation, turn);
    EXPECT_EQ(assets.on_card_.size(), 1U);

    writeModel("orc.glb", glb);
    tell();
    settle();
    EXPECT_TRUE(first.ready() && second.ready() && clip.ready() && skin.ready());
}

// What a player sees with a mod that has no cooked files, over a game that has only these
TEST_F(ReloadTest, FilesOfAModWinOverThoseOfTheGame) {
    ModFiles game{{}, "ann"};
    const auto write_game = [&](const std::string& name, const Bytes& source) {
        const Cooked cooked{Sources{.files = {{name, source}}}.cook(name)};
        game.write(name + ".cooked", {rAs<const char*>(cooked.bytes.data()), cooked.bytes.size()});
    };
    const auto picture = [](vec4u8 color) { return png({16, 16}, std::vector<vec4u8>(256, color)); };
    write_game("sign.png", picture(RED));
    write_game("orc.glb", orc(5).bytes());
    writeRaw("sign.png", GREEN);
    writeRaw("orc.glb", orc(12).bytes());
    files_.write("orc.glb.lua", R"(return { clips = { Bow = { loop = false } } })");
    tell();
    const auto start = [&] {
        assets_.reset();
        assets_.emplace();
        const Log log;
        std::optional<NoWorkers> nobody{std::in_place};
        const auto sign = Assets::i().texture("sign.png");
        const auto orc = Assets::i().model("orc.glb#Orc");
        const auto bow = Assets::i().clip("orc.glb#Bow");
        const auto wrong = Assets::i().model("orc.glb#Ork");
        const std::vector<std::string> names{"orc.glb", "sign.png", "orc.glb#Bwo"};
        const auto group = Assets::i().group(names);
        EXPECT_EQ(wrong.state(), AssetState::LOADING) << "Nobody knows yet.";
        nobody.reset();
        settle();
        EXPECT_EQ(group.progress(), 1.0F);
        EXPECT_EQ(group.failed(), std::vector<std::string>{"orc.glb#Bwo"});
        EXPECT_TRUE(isLike(colorOf(sign), GREEN));
        EXPECT_GT(orc->info().vertices, 100U);
        EXPECT_FALSE(bow->loops());
        EXPECT_EQ(wrong.state(), AssetState::FAILED);
        EXPECT_EQ(count(log.text(), R"(mods/bob/orc.glb: there is no mesh "Ork")"), 1U) << log.text();
        return count(log.text(), "was cooked");
    };
    EXPECT_EQ(start(), 2U);
    EXPECT_EQ(start(), 0U) << "The second start finds them.";

    // Without the settings, which are a part of what was cooked
    files_.remove("orc.glb.lua");
    tell();
    settle();
    EXPECT_TRUE(Assets::i().clip("orc.glb#Bow")->loops());

    const auto sign = Assets::i().texture("sign.png");
    const auto model = Assets::i().model("orc.glb#Orc");
    settle();
    files_.remove("sign.png");
    files_.remove("orc.glb");
    tell();
    expectSwitch(sign, GREEN, RED);
    EXPECT_LT(model->info().vertices, 50U) << "The one of the game";

    // Somebody has damaged what was kept.
    writeRaw("sign.png", GREEN);
    writeRaw("orc.glb", orc(12).bytes());
    files_.write("orc.glb.lua", R"(return { clips = { Bow = { loop = false } } })");
    tell();
    settle();
    for (const auto& path : unwrap(getEntriesInDirectory(kept()))) {
        auto bytes = readFileBytes(path).value_or(Bytes{});
        if (!bytes.empty()) {
            bytes.back() ^= 1U;
            EXPECT_EQ(writeFileAtomic(path, bytes), Result::OK);
        }
    }
    EXPECT_EQ(start(), 2U);
}

// The rules of a game are not for the files of a mod, and the settings for a model that a mod has replaced are not for the new one.
TEST_F(ReloadTest, EveryLayerHasItsOwnRules) {
    ModFiles game{{{"cook.lua", R"(return { { match = "**", max_texture = 4 } })"}, {"big.png.lua", "return { mips = false }"}}, "ann"};
    writeRaw("big.png", RED, {64, 64});
    tell();
    const auto big = Assets::i().texture("big.png");
    settle();
    EXPECT_EQ(big->size(), vec2u(64));
    EXPECT_EQ(big->info().mips, 7U);
    files_.write("cook.lua", R"(return { { match = "big*", max_texture = 32 } })");
    tell();
    settle();
    EXPECT_EQ(big->size(), vec2u(32));
    files_.write("big.png.lua", "return { mips = false }");
    tell();
    settle();
    EXPECT_EQ(big->info().mips, 1U);
    const Log log;
    files_.write("big.png.lua", "return { mips = 3 }");
    tell();
    settle();
    EXPECT_EQ(big->info().mips, 1U);
    EXPECT_EQ(count(log.text(), "mods/bob/big.png.lua:1: mips: expected true or false, got 3"), 1U) << log.text();
}

// A glTF file with its picture beside it. The picture comes later.
TEST_F(ReloadTest, AFileThatWasMissingIsThereNow) {
    Glb glb;
    glb.add("images", R"("uri":"skin.png")");
    glb.add("textures", R"("source":0)");
    glb.addMaterial(R"("name":"Skin","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0})");
    glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}})},
                                 {"TEXCOORD_0", glb.addValues(std::vector<vec2f>{{0, 0}, {1, 0}, {1, 1}})}},
                                -1, R"(,"material":0)")});
    glb.addNode(R"("name":"Orc","mesh":0)");
    files_.write("orc.gltf", glb.json("orc.bin"));
    files_.write("orc.bin", glb.bin);
    tell();
    const auto model = Assets::i().model("orc.gltf");
    const auto skin = Assets::i().material("orc.gltf#Skin");
    const auto picture = Assets::i().texture("other.png");
    settle();
    EXPECT_EQ(model.state(), AssetState::FAILED);
    EXPECT_EQ(picture.state(), AssetState::FAILED);
    writeRaw("skin.png", GREEN);
    writeRaw("other.png", RED);
    tell();
    settle();
    EXPECT_TRUE(model.ready());
    EXPECT_TRUE(isLike(colorOf(skin), GREEN));
    EXPECT_TRUE(isLike(colorOf(picture), RED));
}

// The disk is full, or the folder belongs to somebody else.
TEST_F(ReloadTest, WorksWithoutAFolderToKeepThem) {
    std::filesystem::create_directories(Paths::i().user());
    ASSERT_EQ(writeFileAtomic(kept(), "This is no folder."), Result::OK);
    writeRaw("orc.glb", orc().bytes());
    tell();
    const auto model = Assets::i().model("orc.glb#Orc");
    const auto picture = Assets::i().texture("orc.glb#baseColor");
    settle();
    EXPECT_TRUE(model.ready());
    EXPECT_TRUE(picture.ready());
    std::filesystem::remove(kept());
}

// The next change comes at some moment while a job still cooks the one before it.
TEST_F(ReloadTest, AChangeDuringCookingCounts) {
    writeRaw("sign.png", RED);
    tell();
    const auto sign = Assets::i().texture("sign.png");
    settle();
    for (int i = 0; i < 12; ++i) {
        writeRaw("sign.png", i % 2 == 0 ? BLUE : RED, {400, 400 + i});
        tell();
        for (const Stopwatch time; time.elapsedMSFloat() < as<f32>(i);) {
            std::this_thread::yield();
        }
        writeRaw("sign.png", GREEN, {4, 4 + i});
        tell();
        settle();
        ASSERT_EQ(sign->size(), vec2u(4, 4 + i));
        ASSERT_TRUE(isLike(colorOf(sign), GREEN));
    }
}

// Several changes before anybody has looked at the first one
TEST_F(ReloadTest, OnlyTheLastChangeCounts) {
    writeRaw("sign.png", RED);
    files_.write("materials/sign.lua", R"(return { base_color = "sign.png" })");
    tell();
    const auto sign = Assets::i().texture("sign.png");
    const auto material = Assets::i().material("materials/sign");
    for (int i = 0; i < 30; ++i) {
        const auto color = i % 3 == 0 ? RED : i % 3 == 1 ? GREEN : BLUE;
        writeRaw("sign.png", color);
        tell();
        for (int k = 0; k < i % 4; ++k) {
            frame();
        }
        if (i % 7 == 0) {
            settle();
            EXPECT_TRUE(isLike(colorOf(sign), color)) << i;
            EXPECT_TRUE(isLike(colorOf(material), color)) << i;
        }
    }
    settle();
    EXPECT_TRUE(isLike(colorOf(sign), BLUE));
    EXPECT_TRUE(isLike(colorOf(material), BLUE));
    EXPECT_EQ(Assets::i().on_card_.size(), 1U);
}

// Somebody has read the new facts before anybody was told about the change.
TEST_F(ReloadTest, AChangeCountsAlthoughItsFactsAreKnownAlready) {
    writeModel("orc.glb", orc(10));
    tell();
    const auto model = Assets::i().model("orc.glb#Orc");
    const auto skin = Assets::i().material("orc.glb#Skin");
    settle();
    auto next = orc(12);
    next.lists["materials"].at(0) = R"({"name":"Skin","pbrMetallicRoughness":{"roughnessFactor":0.125}})";
    const auto second = writeModel("orc.glb", next);
    const auto clip = Assets::i().clip("orc.glb#Bow");  // Its data does not fit to the old facts.
    settle();
    EXPECT_TRUE(clip.ready());
    tell();
    settle();
    EXPECT_EQ(model->info().vertices, second.info<cook::MeshInfo>().vertices);
    EXPECT_EQ(skin->look().roughness, 0.125F);
}

// The facts were right from the start, but somebody has still copied the rest of the file.
TEST_F(ReloadTest, ARepairCountsAlthoughTheFactsAreTheSame) {
    const vec2u size{64, 64};
    writePicture("sign.png", RED, size);
    tell();
    const auto sign = Assets::i().texture("sign.png");
    settle();
    const auto good = writePicture("sign.png", GREEN, size);
    auto damaged = good.bytes;
    damaged.back() ^= 1U;
    write("sign.png", damaged);
    tell();
    settle();
    EXPECT_EQ(colorOf(sign), RED);
    write("sign.png", good.bytes);
    tell();
    settle();
    EXPECT_EQ(colorOf(sign), GREEN);
}

#ifdef __linux__
// A file is written while somebody reads it for the first time. What he has read must not count.
TEST_F(ReloadTest, AChangeDuringTheFirstLookCounts) {
    const auto cooked = writeModel("orc.glb", orc());
    tell();
    // Whoever opens a pipe waits until somebody writes into it. The other name is for that.
    const auto file = files_.dir_ / "orc.glb.cooked";
    const auto other_end = testDir() / "pipe";
    std::filesystem::remove(file);
    std::filesystem::remove(other_end);
    ASSERT_EQ(mkfifo(file.c_str(), 0600), 0);
    std::filesystem::create_hard_link(file, other_end);
    ModelHnd model;
    std::jthread asks{[&] {
        threads::setCurrent(ThreadRole::WORKER, "Asks");
        model = Assets::i().model("orc.glb");
    }};
    std::this_thread::sleep_for(100ms);
    std::filesystem::remove(file);
    write("orc.glb", cooked.bytes);
    tell();
    const int pipe = open(other_end.c_str(), O_RDWR);  // Now the reader goes on.
    asks.join();
    close(pipe);
    settle();
    EXPECT_TRUE(model.ready());
    std::filesystem::remove(other_end);
}
#endif

// Reading a material can take long, because it runs scripts. Meanwhile something changes that has been read already.
TEST_F(ReloadTest, AChangeDuringTheFirstLookAtAMaterialCounts) {
    const auto write_leaf = [&](std::string_view roughness) {
        Glb glb = orc();
        glb.addMaterial(fmt::format(R"("name":"Stem","pbrMetallicRoughness":{{"roughnessFactor":{}}})", roughness));
        writeModel("leaf.glb", glb);
    };
    write_leaf("0.5");
    files_.write("surfaces/slow.glsl", "");
    files_.write("surfaces/slow.lua", R"(
        local x = 0
        for i = 1, 5e8 do x = x + i % 7 end
        return { shader = "surfaces/slow.glsl", parameters = {} })");
    files_.write("materials/leaf.lua", R"(return { from = "leaf.glb#Stem", surface = "surfaces/slow" })");
    tell();
    const auto leaf = Assets::i().material("materials/leaf");
    while (!Assets::i().fronts_.known("leaf.glb")) {
        std::this_thread::yield();
    }
    write_leaf("0.25");
    tell();
    settle();
    EXPECT_TRUE(leaf.ready());
    EXPECT_EQ(leaf->look().roughness, 0.25F);
}

// The same with a file that goes away while it runs.
TEST_F(ReloadTest, AMaterialMayGoWhileItIsRead) {
    const std::string slow = "local x = 0 for i = 1, 5e8 do x = x + i % 7 end return ";
    files_.write("materials/a.lua", slow + R"({ from = "mle/materials/standard" })");
    files_.write("materials/b.lua", slow + "3");
    for (const std::string name : {"materials/a", "materials/b"}) {
        tell();
        const auto material = Assets::i().material(name);
        const auto runs = [] {
            const std::scoped_lock lock{Assets::i().mutex_};
            return Assets::i().queue_.empty();
        };
        while (!runs()) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(100ms);
        files_.remove(name + ".lua");
        tell();
        settle();
        EXPECT_NE(material.state(), AssetState::LOADING) << name;
    }
}

// Nobody has built the game since the source has changed, and somebody only wants what is new in it.
TEST_F(ReloadTest, WhatIsMissingInAnOldFileIsCooked) {
    writeModel("orc.glb", orc());
    writeModel("leaf.glb", orc());
    auto more = orc();
    more.addNode(R"("name":"Second","mesh":0,"skin":0)");
    more.addMaterial(R"("name":"Stem","pbrMetallicRoughness":{"roughnessFactor":0.25})");
    writeRaw("orc.glb", more.bytes());
    writeRaw("leaf.glb", more.bytes());
    tell();
    const auto model = Assets::i().model("orc.glb#Second");
    const auto material = Assets::i().material("leaf.glb#Stem");
    settle();
    settle();
    EXPECT_TRUE(model.ready());
    EXPECT_TRUE(material.ready());
    EXPECT_EQ(material->look().roughness, 0.25F);
}

// A loading screen waits until it is cooked. Otherwise the layer would start without it.
TEST_F(ReloadTest, AGroupWaitsForWhatIsNewInAnOldFile) {
    writeModel("orc.glb", orc());
    auto more = orc();
    more.addNode(R"("name":"Second","mesh":0,"skin":0)");
    writeRaw("orc.glb", more.bytes());
    tell();
    const Log log;
    const std::vector<std::string> names{"orc.glb#Second", "orc.glb"};
    const auto group = Assets::i().group(names);
    settle();
    EXPECT_EQ(group.progress(), 1.0F);
    EXPECT_TRUE(group.failed().empty());
    EXPECT_EQ(group.state_->entries[1].assets.size(), 5U) << "Both models and the clip, and the first one of each kind";
    EXPECT_EQ(count(log.text(), "there is no"), 0U) << log.text();
}

// The cooked file is damaged, and nobody can cook its source either. Then it is over.
TEST_F(ReloadTest, NobodyTriesForEver) {
    auto cooked = writePicture("sign.png", RED, {64, 64});
    cooked.bytes.back() ^= 1U;
    write("sign.png", cooked.bytes);
    writeRaw("sign.png", Bytes(100));
    tell();
    const Log log;
    const auto sign = Assets::i().texture("sign.png");
    settle();
    EXPECT_EQ(sign.state(), AssetState::FAILED);
    EXPECT_LE(count(log.text(), "is damaged"), 2U) << log.text();
}

// Somebody has just thrown away the old facts, and nobody has read the new ones yet.
TEST_F(ReloadTest, AChangeCountsAlsoWithoutTheOldFacts) {
    writeModel("orc.glb", orc(10));
    tell();
    const auto model = Assets::i().model("orc.glb#Orc");
    settle();
    auto& fronts = Assets::i().fronts_;
    fronts.forget(fronts.known("orc.glb"));
    const auto second = writeModel("orc.glb", orc(12));
    tell();
    settle();
    EXPECT_EQ(model->info().vertices, second.info<cook::MeshInfo>().vertices);
}

// Every file needs the rules, but one message about them is enough.
TEST_F(ReloadTest, AMistakeInTheRulesIsSaidOnce) {
    std::array<TextureHnd, 5> pictures;
    const auto name = [&](const TextureHnd& picture) { return fmt::format("{}.png", &picture - pictures.data()); };
    std::ranges::for_each(pictures, [&](const TextureHnd& picture) { writeRaw(name(picture), RED); });
    tell();
    std::ranges::for_each(pictures, [&](TextureHnd& picture) { picture = Assets::i().texture(name(picture)); });
    settle();
    for (int round = 0; round < 2; ++round) {
        const Log log;
        files_.write("cook.lua", "return {");
        tell();
        settle();
        EXPECT_EQ(count(log.text(), "cook.lua:1"), 1U) << log.text();
        EXPECT_TRUE(std::ranges::all_of(pictures, &TextureHnd::ready));
    }
}
