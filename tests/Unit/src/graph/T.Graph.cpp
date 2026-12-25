#include "GraphTest.h"

namespace {
class GraphTest : public ::testing::Test {
  protected:
    GpuFrame frame_;
    GraphCache cache_;
};
using GraphDeathTest = GraphTest;

constexpr GraphImageCI CHAIN{.format = Fmt::RGBA8, .extent = {64, 32}, .mips = 5, .layers = 6};
}  // namespace

TEST_F(GraphTest, PartsOfPartsCountFromTheirBeginning) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", CHAIN);
    EXPECT_EQ(image.range(), (ImageRange{.mips = 5, .layers = 6}));
    const auto part = image.mips(1, 3).layers(2, 3).mip(1).layer(2);
    EXPECT_EQ(part.range(), (ImageRange{.mip = 2, .mips = 1, .layer = 4, .layers = 1}));
    EXPECT_EQ(part.extent(), vec2u(16, 8));
    EXPECT_TRUE(image.layers(3, 1).range().array) << "whoever asks for several layers gets an array";
}

TEST_F(GraphTest, TheSameImportIsOneResource) {
    const auto image = fakeImage("Image", CHAIN);
    const auto buffer = fakeBuffer("Buffer");
    Graph g{frame_, cache_};
    // Two systems that know nothing of each other
    g.compute("First").write(g.import(*image).mip(0)).write(g.import(*buffer));
    g.compute("Second").sample(g.import(*image).mip(0)).read(g.import(*buffer)).keep();
    (void)planOf(g);
    EXPECT_EQ(cache_.plan_.slots.size(), 2U);
    EXPECT_EQ(cache_.plan_.barriersBefore(1).size(), 2U);
}

// Mistakes in the code that calls. Each message has to name what is wrong and where.

TEST_F(GraphDeathTest, HandlesAreForOneGraph) {
    GraphImage old;
    {
        Graph g{frame_, cache_};
        old = g.image("Old", CHAIN);
    }
    Graph g{frame_, cache_};
    (void)g.image("New", CHAIN);
    EXPECT_DEATH(g.compute("Late").sample(old), "pass 'Late' uses the image 'Old', which does not belong to this graph");
    EXPECT_DEATH(g.compute("Never").sample(GraphImage{}), "pass 'Never' uses the image '', which does not belong to this graph");
    EXPECT_DEATH((Graph{frame_, cache_}), "another graph still uses this cache");

    GraphCache other_cache;
    {
        const Graph first{frame_, other_cache};
    }
    Graph other{frame_, other_cache};  // The second one of its cache, like g
    const auto foreign = other.image("Foreign", CHAIN);
    EXPECT_DEATH(g.compute("Mixed").sample(foreign), "pass 'Mixed' uses the image 'Foreign', which does not belong to this graph");
}

TEST_F(GraphDeathTest, TargetsHaveToFit) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", CHAIN);
    const auto depth = g.image("Depth", {.format = Fmt::D32F, .extent = {64, 32}});
    auto pass = g.graphics("Draw");
    pass.color(image.mip(1).layer(0), Clear{});
    EXPECT_DEATH(pass.color(image.mip(0), Clear{}), "pass 'Draw' draws into 'Image': name one mip and one layer");
    EXPECT_DEATH(pass.color(depth, Clear{}), "pass 'Draw' cannot use 'Depth' like this, because its format is D32F");
    EXPECT_DEATH(pass.depth(image.mip(1).layer(1), Clear{}), "pass 'Draw' cannot use 'Image' like this, because its format is RGBA8");
    EXPECT_DEATH(pass.depth(depth, Clear{}), "pass 'Draw' draws into 'Image' with 32x16 pixels and into 'Depth' with 64x32");
}

TEST_F(GraphDeathTest, NamesWhatDoesNotExist) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", CHAIN);
    const auto small = g.image("Small", {.format = Fmt::RGBA8, .extent = {8, 8}});
    EXPECT_DEATH((void)image.mips(1, 2).mip(2), "'Image' has 2 mips here, and not 1 from 2 on");
    EXPECT_DEATH((void)image.layers(5, 2), "'Image' has 6 layers here, and not 2 from 5 on");
    EXPECT_DEATH((void)g.image("Nothing", {.extent = {8, 8}}), "image 'Nothing' cannot have the format UNDEFINED");
    EXPECT_DEATH((void)g.image("Flat", {.format = Fmt::R8, .extent = {8, 8}, .layers = 0}), "image 'Flat' cannot have .* 0 layers");
    EXPECT_DEATH(g.copy(image, small), "'Image' cannot be copied to 'Small'");
    EXPECT_DEATH(g.copy(small, g.buffer("Tiny", 255)), "'Small' with 256 bytes does not fit into 'Tiny' with 255");
}

TEST_F(GraphDeathTest, AnImportEndsInOneLayout) {
    const auto picture = fakeImage("Picture", CHAIN);
    Graph g{frame_, cache_};
    (void)g.import(*picture);
    EXPECT_DEATH((void)g.import(*picture, vk::ImageLayout::ePresentSrcKHR), "'Picture' is in this graph already, and it cannot end in two layouts");
}

// Two views of the world in one frame would get the pictures of each other.
TEST_F(GraphDeathTest, AHistoryIsDrawnOnceInAFrame) {
    const GraphHistoryCI ci{.format = Fmt::RGBA8, .extent = {8, 8}};
    const GraphImageCI like{.format = ci.format, .extent = ci.extent};
    frame_.number_ = 7;
    cache_.histories_.push_back({.name = "Lit", .like = like, .images = {fakeImage("Lit", like), fakeImage("Lit", like)}, .drawn = 7});
    Graph g{frame_, cache_};
    EXPECT_DEATH((void)g.history("Lit", ci), "another graph of this frame has drawn the history 'Lit'");
    EXPECT_DEATH((void)g.history("Lit", {.format = ci.format, .extent = {9, 9}}), "another graph of this frame has drawn the history 'Lit'");
}

TEST_F(GraphDeathTest, PassesAreDeclaredOneAfterTheOther) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", CHAIN);
    auto first = g.compute("First");
    auto second = g.compute("Second");
    EXPECT_DEATH(first.sample(image), "nothing can be added to a pass .* here 'Second'");
    second.run([](Pass&) {});
    EXPECT_DEATH(second.sample(image), "nothing can be added to a pass after run");
    const GraphHistoryCI ci{.format = Fmt::RGBA8, .extent = {8, 8}};
    (void)g.history("Lit", ci);
    EXPECT_DEATH((void)g.history("Lit", ci), "the history 'Lit' is already in this graph");
}
