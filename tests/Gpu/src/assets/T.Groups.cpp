#include <algorithm>

#include "AssetsTest.h"

// A loading screen for a zone, with mistakes in the data of the game
TEST_F(AssetsTest, AGroupGetsToTheEndAndNamesWhatHasFailed) {
    writeModel("orc.glb", orc());
    std::vector<std::string> names{"orc.glb#Orc", "orc.glb#Bow", "orc.glb#baseColor", "orc.glb#Bwo", "nothing.glb#Orc"};
    for (int i = 0; i < 30; ++i) {
        names.push_back(fmt::format("{}.png", i));
        writePicture(names.back(), {i, 0, 0, 255}, {64, 64});
    }
    files_.write("7.png.cooked", "Not any more");
    tell();
    const auto group = Assets::i().group(names);
    f32 last = 0.0F;
    while (last < 1.0F) {
        frame();
        const f32 now = onMain([&] { return group.progress(); });
        EXPECT_GE(now, last);
        last = now;
    }
    EXPECT_EQ(onMain([&] { return group.failed(); }), (std::vector<std::string>{"orc.glb#Bwo", "nothing.glb#Orc", "7.png"}));
    // What the game asks for now does not begin with a stand-in.
    onMain([] {
        EXPECT_TRUE(Assets::i().model("orc.glb#Orc").ready());
        EXPECT_TRUE(Assets::i().clip("orc.glb#Bow").ready());
        EXPECT_TRUE(Assets::i().texture("3.png").ready());
    });
    settle();
    EXPECT_EQ(group.progress(), 1.0F);
    EXPECT_EQ(AssetGroup{}.progress(), 1.0F);
    EXPECT_EQ(Assets::i().group({}).progress(), 1.0F);
}

TEST_F(AssetsTest, AGroupTakesAllModelsAndClipsOfAWholeFile) {
    auto glb = orc();
    glb.addNode(R"("name":"Second","mesh":0,"skin":0)");
    writeModel("orcs.glb", glb);
    tell();
    const std::vector<std::string> names{"orcs.glb"};
    const auto group = Assets::i().group(names);
    settle();
    EXPECT_TRUE(group.failed().empty());
    for (const auto* const name : {"orcs.glb", "orcs.glb#Orc", "orcs.glb#Second"}) {
        EXPECT_TRUE(Assets::i().model(name).ready()) << name;
    }
    EXPECT_TRUE(Assets::i().clip("orcs.glb").ready() && Assets::i().clip("orcs.glb#Bow").ready());
    settle();
}

// Without a disk in the middle of a fight
TEST_F(AssetsTest, PreparedFactsNeedNoFile) {
    const auto cooked = writeModel("orc.glb", orc());
    writePicture("red.png", RED, {64, 32});
    tell();
    const std::vector<std::string> names{"orc.glb#Orc", "nothing.glb", "red.png"};
    const auto facts = Assets::i().prepare(std::span{names}.first(2));
    Assets::i().prepare(std::span{names}.last(1));  // Whoever does not look at it gets the facts too.
    waitForJobs();
    EXPECT_EQ(facts.progress(), 1.0F);
    EXPECT_EQ(facts.failed(), std::vector<std::string>{"nothing.glb"});
    EXPECT_EQ(Assets::i().memory().used, 0U) << "It loads nothing.";

    std::optional<NoWorkers> nobody{std::in_place};  // One of them would find out that the file is gone.
    files_.remove("orc.glb.cooked");
    tell();
    const auto model = Assets::i().model("orc.glb#Orc");
    EXPECT_EQ(model.state(), AssetState::LOADING);
    EXPECT_EQ(model->info().vertices, cooked.info<cook::MeshInfo>().vertices);
    const auto red = Assets::i().texture("red.png");
    EXPECT_EQ(red.state(), AssetState::LOADING);
    EXPECT_EQ(red->size(), vec2u(64, 32)) << "A menu knows the size before there is a picture.";
    nobody.reset();
    settle();
    EXPECT_EQ(model.state(), AssetState::FAILED) << "It is really gone.";
}
