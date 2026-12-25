#include <algorithm>
#include <array>
#include <span>
#include <string_view>

#include "GraphTest.h"

namespace {
using Stage = vk::PipelineStageFlagBits2;
using Access = vk::AccessFlagBits2;
using Layout = vk::ImageLayout;

template <typename Bit>
struct Word {
    Bit bit;
    std::string_view word;
};
constexpr std::array STAGES = {
    Word{Stage::eAllCommands, "all"},
    Word{Stage::eDrawIndirect, "indirect"},
    Word{Stage::eIndexInput, "index"},
    Word{Stage::eVertexShader, "vertex"},
    Word{Stage::eFragmentShader, "pixel"},
    Word{Stage::eComputeShader, "compute"},
    Word{Stage::eEarlyFragmentTests, "early"},
    Word{Stage::eLateFragmentTests, "late"},
    Word{Stage::eColorAttachmentOutput, "color"},
    Word{Stage::eAllTransfer, "copy"},
    Word{Stage::eHost, "cpu"},
};
constexpr std::array ACCESSES = {
    Word{Access::eMemoryRead, "read"},
    Word{Access::eMemoryWrite, "write"},
    Word{Access::eIndirectCommandRead, "numbers"},
    Word{Access::eIndexRead, "indices"},
    Word{Access::eShaderSampledRead, "sample"},
    Word{Access::eShaderStorageRead, "load"},
    Word{Access::eShaderStorageWrite, "store"},
    Word{Access::eDepthStencilAttachmentRead, "test"},
    Word{Access::eDepthStencilAttachmentWrite, "depth"},
    Word{Access::eColorAttachmentRead, "blend"},
    Word{Access::eColorAttachmentWrite, "draw"},
    Word{Access::eTransferRead, "from"},
    Word{Access::eTransferWrite, "to"},
    Word{Access::eHostRead, "read"},
};
constexpr std::array LAYOUTS = {
    Word{Layout::eUndefined, "nothing"},        Word{Layout::eReadOnlyOptimal, "read"},    Word{Layout::eGeneral, "storage"},
    Word{Layout::eAttachmentOptimal, "target"}, Word{Layout::eTransferSrcOptimal, "from"}, Word{Layout::eTransferDstOptimal, "to"},
    Word{Layout::ePresentSrcKHR, "present"},
};

template <typename Flags>
std::string wordsFor(Flags flags, const auto& words) {
    std::string ret;
    for (const auto& [bit, word] : words) {
        if (flags & bit) {
            ret += fmt::format(" {}", word);
            flags &= ~Flags{bit};
        }
    }
    return flags ? " and something unknown" : ret;  // Nothing can hide.
}
std::string text(const GraphPlan::Scope& scope) {
    return fmt::format("{}:{}", wordsFor(scope.stages, STAGES).substr(1), wordsFor(scope.access, ACCESSES));
}

/// All barriers, one in each line: "<before which pass> | <image> <old layout> > <new layout> | <stages>: <accesses> > <stages>: <accesses>".
/// Those for buffers have no image. The first one, for the frame before, is always the same and left out here.
std::string barriersOf(Graph& g) {
    const auto& plan = planOf(g);
    const auto& desc = g.cache_.desc_;
    std::string ret = "\n";
    const auto add = [&](const std::string& when, std::span<const GraphPlan::Barrier> barriers) {
        for (const auto& barrier : barriers) {
            ret += when + " | ";
            if (barrier.slot != NO_INDEX) {
                const auto layout = [](Layout l) { return std::ranges::find(LAYOUTS, l, &Word<Layout>::bit)->word; };
                ret += fmt::format("{} {} > {} | ", GraphDesc::nameOf(desc.resources[plan.slots[barrier.slot].resource], barrier.range), layout(barrier.from),
                                   layout(barrier.to));
            }
            ret += fmt::format("{} > {}\n", text(barrier.src), text(barrier.dst));
        }
    };
    const auto start = plan.barriersAtStart();
    EXPECT_EQ(text(start.front().src) + " > " + text(start.front().dst), "all: write > all: read write");
    add("start", start.subspan(1));
    for (u32 step = 0; step < plan.steps.size(); ++step) {
        add(GraphDesc::nameOf(desc.passes[plan.steps[step]]), plan.barriersBefore(step));
    }
    add("end", plan.barriersAtEnd());
    return ret;
}

/// Names of the passes that run
std::string passesOf(Graph& g) {
    std::string ret;
    for (const u32 pass : planOf(g).steps) {
        ret += (ret.empty() ? "" : ", ") + GraphDesc::nameOf(g.cache_.desc_.passes[pass]);
    }
    return ret;
}

class PlanTest : public ::testing::Test {
  protected:
    static constexpr GraphImageCI COLOR{.format = Fmt::RGBA8, .extent = {64, 64}};
    static constexpr GraphImageCI DEPTH{.format = Fmt::D32F, .extent = {64, 64}};

    GpuFrame frame_;
    GraphCache cache_;
    ImageHnd screen_ = fakeImage("Screen", COLOR);  // Whatever goes in there is needed.
};
}  // namespace

// Barriers

TEST_F(PlanTest, ReadAfterWrite) {
    Graph g{frame_, cache_};
    const auto scene = g.image("Scene", COLOR);
    g.graphics("Draw").color(scene, Clear{});
    g.graphics("Look").sample(scene).color(g.import(*screen_), Discard{});
    EXPECT_EQ(barriersOf(g), R"(
start | Scene nothing > target | all: write > color: blend draw
start | Screen read > target | all: write > color: blend draw
Look | Scene target > read | color: draw > vertex pixel: sample
end | Screen target > read | color: draw > all: read write
)");
}

TEST_F(PlanTest, TenReadersNeedOneBarrier) {
    Graph g{frame_, cache_};
    const auto scene = g.image("Scene", COLOR);
    g.compute("Make").write(scene);
    for (u32 i = 0; i < 5; ++i) {
        g.compute("Compute", i).sample(scene).keep();
        g.graphics("Draw", i).sample(scene).keep();
    }
    EXPECT_EQ(barriersOf(g), R"(
start | Scene nothing > storage | all: write > compute: store
Compute 0 | Scene storage > read | compute: store > vertex pixel compute: sample
)");
}

TEST_F(PlanTest, WriteAfterWrite) {
    Graph g{frame_, cache_};
    const auto screen = g.import(*screen_);
    g.graphics("Ground").color(screen, Clear{});
    g.graphics("Trees").color(screen, Keep{});
    EXPECT_EQ(barriersOf(g), R"(
start | Screen read > target | all: write > color: blend draw
Trees | Screen target > target | color: draw > color: blend draw
end | Screen target > read | color: draw > all: read write
)");
}

TEST_F(PlanTest, WriteAfterReadersInSeveralStages) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", COLOR);
    g.compute("First").write(image);
    g.compute("Compute").sample(image).keep();
    g.graphics("Draw").sample(image).keep();
    g.compute("Second").write(image);
    g.compute("Look").sample(image).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Image nothing > storage | all: write > compute: store
Compute | Image storage > read | compute: store > vertex pixel compute: sample
Second | Image read > storage | vertex pixel compute: > compute: store
Look | Image storage > read | compute: store > compute: sample
)");
}

TEST_F(PlanTest, StorageKeepsItsLayoutAndStillNeedsABarrier) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", COLOR);
    g.compute("First").write(image);
    g.compute("Second").readWrite(image);
    g.compute("Third").readWrite(image).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Image nothing > storage | all: write > compute: store
Second | Image storage > storage | compute: store > compute: load store
Third | Image storage > storage | compute: store > compute: load store
)");
}

TEST_F(PlanTest, OverlapIsOnlyForPassesThatAllSaySo) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", COLOR);
    const auto buffer = g.buffer("Buffer", 64);
    g.compute("Part", 0).write(image).write(buffer);
    for (u32 i = 1; i < 4; ++i) {
        g.compute("Part", i).readWrite(image).readWrite(buffer).overlap();
    }
    g.compute("Part", 4).readWrite(image).readWrite(buffer).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Image nothing > storage | all: write > compute: store
Part 1 | Image storage > storage | compute: store > compute: load store
Part 1 | compute: store > compute: load store
Part 4 | Image storage > storage | compute: store > compute: load store
Part 4 | compute: store > compute: load store
)");
}

// Two systems that know nothing of each other can write the same places.
TEST_F(PlanTest, OverlapIsOnlyForPassesInARowWithTheSameName) {
    Graph g{frame_, cache_};
    const auto lights = g.import(*screen_);
    const auto other = g.buffer("Other", 64);
    g.compute("Lamps", 0).readWrite(lights).overlap();
    g.compute("Lamps", 1).readWrite(lights).overlap();
    g.compute("Fires", 0).readWrite(lights).overlap();
    g.compute("Fires", 1).readWrite(lights).overlap();
    g.compute("Nobody").write(other);  // It does not run, and still separates them.
    g.compute("Fires", 0).readWrite(lights).overlap();
    EXPECT_EQ(barriersOf(g), R"(
start | Screen read > storage | all: write > compute: load store
Fires 0 | Screen storage > storage | compute: store > compute: load store
Fires 0 | Screen storage > storage | compute: store > compute: load store
end | Screen storage > read | compute: store > all: read write
)");
}

TEST_F(PlanTest, ABarrierForAnotherBufferDoesNotEndAnOverlap) {
    Graph g{frame_, cache_};
    const auto a = g.buffer("A", 64);
    const auto b = g.buffer("B", 32);
    g.compute("Clear").write(a).write(b);
    g.compute("Part", 0).write(a).overlap();
    g.compute("Part", 1).write(a).readWrite(b).overlap();
    g.compute("Part", 2).write(a).overlap();
    g.compute("Look").read(a).read(b).keep();
    EXPECT_EQ(barriersOf(g), R"(
Part 0 | compute: store > compute: store
Part 1 | compute: store > compute: load store
Look | compute: store > compute: load
)");
}

TEST_F(PlanTest, MipsOneAfterTheOther) {
    Graph g{frame_, cache_};
    const auto chain = g.image("Chain", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 4});
    g.graphics("First").color(chain.mip(0), Discard{});
    for (u32 mip = 1; mip < 4; ++mip) {
        g.compute("Down", mip).sample(chain.mip(mip - 1)).write(chain.mip(mip));
    }
    g.graphics("Look").sample(chain).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Chain mip 0 nothing > target | all: write > color: blend draw
start | Chain mips 1 to 3 nothing > storage | all: write > compute: store
Down 1 | Chain mip 0 target > read | color: draw > vertex pixel compute: sample
Down 2 | Chain mip 1 storage > read | compute: store > vertex pixel compute: sample
Down 3 | Chain mip 2 storage > read | compute: store > vertex pixel compute: sample
Look | Chain mip 3 storage > read | compute: store > vertex pixel: sample
)");
}

TEST_F(PlanTest, CascadesFromCoarseToFine) {
    Graph g{frame_, cache_};
    const auto rays = g.image("Rays", {.format = Fmt::RGBA16F, .extent = {64, 64}, .layers = 4});
    for (u32 c = 0; c < 4; ++c) {
        g.compute("Trace", c).write(rays.layer(c));  // Nothing between them
    }
    for (u32 c = 3; c-- > 0;) {
        g.compute("Merge", c).sample(rays.layer(c + 1)).readWrite(rays.layer(c));
    }
    g.graphics("Look").sample(rays.layer(0)).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Rays nothing > storage | all: write > compute: store
Merge 2 | Rays layer 3 storage > read | compute: store > compute: sample
Merge 2 | Rays layer 2 storage > storage | compute: store > compute: load store
Merge 1 | Rays layer 2 storage > read | compute: store > compute: sample
Merge 1 | Rays layer 1 storage > storage | compute: store > compute: load store
Merge 0 | Rays layer 1 storage > read | compute: store > compute: sample
Merge 0 | Rays layer 0 storage > storage | compute: store > compute: load store
Look | Rays layer 0 storage > read | compute: store > vertex pixel: sample
)");
}

TEST_F(PlanTest, NeighboursWithTheSameChangeShareABarrier) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 4, .layers = 4});
    g.compute("All").write(image);
    g.compute("Middle").sample(image.mips(1, 2).layers(1, 2)).keep();
    g.compute("Rest").write(image);
    g.compute("Look").sample(image).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Image nothing > storage | all: write > compute: store
Middle | Image mips 1 to 2 layers 1 to 2 storage > read | compute: store > compute: sample
Rest | Image mip 0 storage > storage | compute: store > compute: store
Rest | Image mips 1 to 2 layers 1 to 2 read > storage | compute: > compute: store
Rest | Image mips 1 to 2 layer 3 storage > storage | compute: store > compute: store
Rest | Image mips 1 to 3 layer 0 storage > storage | compute: store > compute: store
Rest | Image mip 3 layers 1 to 3 storage > storage | compute: store > compute: store
Look | Image storage > read | compute: store > compute: sample
)");
}

TEST_F(PlanTest, DepthIsTestedAndSampledAtOnce) {
    Graph g{frame_, cache_};
    const auto depth = g.image("Depth", DEPTH);
    const auto screen = g.import(*screen_);
    g.graphics("Ground").depth(depth, Clear{});
    g.graphics("Water").sample(depth).depthRead(depth).color(screen, Clear{});
    g.compute("Fog").sample(depth).keep();
    g.graphics("Glass").depthRead(depth).color(screen, Keep{});
    EXPECT_EQ(barriersOf(g), R"(
start | Depth nothing > target | all: write > early late: test depth
start | Screen read > target | all: write > color: blend draw
Water | Depth target > read | early late: depth > vertex pixel compute early late: sample test
Glass | Screen target > target | color: draw > color: blend draw
end | Screen target > read | color: draw > all: read write
)");
}

TEST_F(PlanTest, CopiesHaveALayoutOfTheirOwn) {
    const auto file = fakeBuffer("File", true);
    Graph g{frame_, cache_};
    const auto scene = g.image("Scene", COLOR);
    const auto copy = g.image("Copy", COLOR);
    g.graphics("Draw").color(scene, Clear{});
    g.copy("Screenshot").from(scene).to(g.import(*file));
    g.copy("Twice").from(scene).to(copy);
    g.graphics("Look").sample(scene).sample(copy).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | Scene nothing > target | all: write > color: blend draw
start | Copy nothing > to | all: write > copy: to
Screenshot | Scene target > from | color: draw > copy: from
Look | Scene from > read | copy: > vertex pixel: sample
Look | Copy to > read | copy: to > vertex pixel: sample
end | copy: to > cpu: read
)");
}

TEST_F(PlanTest, BuffersThatStayNeedNothingAtTheStartAndTheEnd) {
    const auto particles = fakeBuffer("Particles");
    Graph g{frame_, cache_};
    const auto draws = g.buffer("Draws", 64);
    g.compute("Move").readWrite(g.import(*particles)).write(draws);
    g.graphics("Draw").indirect(draws).read(g.import(*particles)).keep();
    g.graphics("Shadow").indirect(draws).index(draws).keep();
    EXPECT_EQ(barriersOf(g), R"(
Draw | compute: store > indirect index: numbers indices
Draw | compute: store > vertex pixel: load
)");
}

TEST_F(PlanTest, TheCpuSeesWhatWasWrittenAlsoWhenAPassHasReadItSince) {
    const auto numbers = fakeBuffer("Numbers", true);
    const auto old = fakeBuffer("Old", true);
    Graph g{frame_, cache_};
    g.compute("Write").write(g.import(*numbers));
    g.compute("Read").read(g.import(*numbers)).read(g.import(*old)).keep();
    EXPECT_EQ(barriersOf(g), R"(
Read | compute: store > compute: load
end | compute: > cpu: read
)");
}

TEST_F(PlanTest, ImportedImagesComeBackToTheirLayout) {
    const auto atlas = fakeImage("Atlas", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 2});
    const auto fresh = fakeImage("Fresh", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 2}, false);
    Graph g{frame_, cache_};
    g.compute("Read").sample(g.import(*atlas)).keep();
    g.compute("Write").write(g.import(*fresh).mip(1));
    g.copy("Change").to(g.import(*atlas).mip(1));
    EXPECT_EQ(barriersOf(g), R"(
start | Fresh mip 1 nothing > storage | all: write > compute: store
Change | Atlas mip 1 read > to | compute: > copy: to
end | Atlas mip 1 to > read | copy: to > all: read write
end | Fresh mip 0 nothing > read | all: write > all: read write
end | Fresh mip 1 storage > read | compute: store > all: read write
)");
}

TEST_F(PlanTest, ThePictureOfAWindowStartsEmptyAndIsShown) {
    Graph g{frame_, cache_};
    const auto scene = g.image("Scene", COLOR);
    g.graphics("Draw").color(scene, Clear{});
    g.copy(scene, g.import(*screen_, Layout::ePresentSrcKHR));
    EXPECT_EQ(barriersOf(g), R"(
start | Scene nothing > target | all: write > color: blend draw
start | Screen nothing > to | all: write > copy: to
Copy | Scene target > from | color: draw > copy: from
end | Screen to > present | copy: to > all: read write
)");
}

TEST_F(PlanTest, HistoryStaysReadableAndTheNewOneStartsEmpty) {
    frame_.number_ = 7;
    cache_.histories_.push_back({.name = "Lit", .like = COLOR, .drawn = 6});
    cache_.histories_.back().images = {fakeImage("Lit", COLOR), fakeImage("Lit", COLOR)};
    Graph g{frame_, cache_};
    const auto lit = g.history("Lit", {.format = COLOR.format, .extent = COLOR.extent});
    EXPECT_TRUE(lit.prev_valid);
    g.compute("Blend").sample(lit.prev).write(lit.cur);
    EXPECT_EQ(barriersOf(g), R"(
start | Lit nothing > storage | all: write > compute: store
end | Lit storage > read | compute: store > all: read write
)");
}

TEST_F(PlanTest, SharedImagesWaitForWhoHadThemBefore) {
    Graph g{frame_, cache_};
    const auto a = g.image("A", COLOR);
    const auto b = g.image("B", COLOR);
    const auto screen = g.import(*screen_);
    g.graphics("DrawA").color(a, Clear{});
    g.graphics("LookA").sample(a).color(screen, Clear{});
    g.graphics("DrawB").color(b, Clear{});
    g.graphics("LookB").sample(b).color(screen, Keep{});
    EXPECT_EQ(barriersOf(g), R"(
start | A nothing > target | all: write > color: blend draw
start | Screen read > target | all: write > color: blend draw
LookA | A target > read | color: draw > vertex pixel: sample
DrawB | A nothing > target | vertex pixel: > color: blend draw
LookB | A target > read | color: draw > vertex pixel: sample
LookB | Screen target > target | color: draw > color: blend draw
end | Screen target > read | color: draw > all: read write
)");
}

TEST_F(PlanTest, NobodyWaitsForTheWritesOfAnotherOverlapInASharedBuffer) {
    Graph g{frame_, cache_};
    const auto a = g.buffer("A", 64);
    const auto b = g.buffer("B", 64);
    g.compute("WriteA").write(a).overlap().keep();
    g.compute("WriteB").write(b).overlap().keep();  // In the place of A, whose writes have to be over
    EXPECT_EQ(barriersOf(g), R"(
WriteB | compute: store > compute: store
)");
}

TEST_F(PlanTest, NeighboursKeepTheirPixelsNextToAnEmptyOne) {
    Graph g{frame_, cache_};
    const auto a = g.image("A", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 2});
    const auto b = g.image("B", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 2});
    g.compute("WriteA").write(a).keep();
    g.compute("First").write(b.mip(0)).keep();  // In the place of A
    g.compute("Both").write(b).keep();
    EXPECT_EQ(barriersOf(g), R"(
start | A nothing > storage | all: write > compute: store
First | A mip 0 nothing > storage | compute: store > compute: store
Both | A mip 0 storage > storage | compute: store > compute: store
Both | A mip 1 nothing > storage | compute: store > compute: store
)");
}

// What is left out

TEST_F(PlanTest, AChainWithoutAUserDisappears) {
    Graph g{frame_, cache_};
    std::vector<GraphImage> images;
    for (u32 i = 0; i < 5; ++i) {
        images.push_back(g.image("Image", COLOR));
        auto pass = g.compute("Pass", i);
        if (i > 0) {
            pass.sample(images[i - 1]);
        }
        pass.write(images[i]);
    }
    EXPECT_EQ(passesOf(g), "");
    EXPECT_TRUE(cache_.plan_.slots.empty());

    g.graphics("User").sample(images[2]).color(g.import(*screen_), Discard{});
    EXPECT_EQ(passesOf(g), "Pass 0, Pass 1, Pass 2, User");
}

TEST_F(PlanTest, WhatStaysIsNeeded) {
    const auto stays = fakeBuffer("Stays");
    Graph g{frame_, cache_};
    const auto nobody = g.image("Nobody", COLOR);
    const auto lit = g.history("Lit", {.format = COLOR.format, .extent = COLOR.extent});
    g.compute("Image").write(g.import(*screen_));
    g.compute("Buffer").write(g.import(*stays));
    g.compute("History").write(lit.cur);
    g.compute("Kept").write(nobody).keep();
    g.compute("Nobody").write(nobody);
    g.compute("Reader").sample(nobody);
    EXPECT_EQ(passesOf(g), "Image, Buffer, History, Kept");
}

TEST_F(PlanTest, WhatIsReplacedIsNotNeeded) {
    Graph g{frame_, cache_};
    const auto screen = g.import(*screen_);
    g.graphics("Lost").color(screen, Clear{});
    g.graphics("Ground").color(screen, Clear{});
    g.compute("Sparks").write(screen);  // These may write only some of the pixels, so the ground stays.
    g.copy("Icon").to(screen);
    EXPECT_EQ(passesOf(g), "Ground, Sparks, Icon");
}

TEST_F(PlanTest, OnlyTheNeededPartsAreMade) {
    Graph g{frame_, cache_};
    const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 3, .layers = 2});
    for (u32 mip = 0; mip < 3; ++mip) {
        g.compute("Mip", mip).write(image.mip(mip).layer(0));
        g.compute("Other", mip).write(image.mip(mip).layer(1));
    }
    g.graphics("Look").sample(image.mips(1, 2).layer(1)).keep();
    EXPECT_EQ(passesOf(g), "Other 1, Other 2, Look");
}

TEST_F(PlanTest, StoresOnlyWhatSomebodyReads) {
    Graph g{frame_, cache_};
    const auto color = g.image("Color", COLOR);
    const auto depth = g.image("Depth", DEPTH);
    const auto screen = g.import(*screen_);
    g.graphics("First").color(color, Clear{}).depth(depth, Clear{});
    g.graphics("Second").color(color, Keep{}).depth(depth, Keep{});
    g.graphics("Third").color(color, Discard{}).color(screen, Clear{});
    (void)planOf(g);
    const std::vector<u8> expected = {0, 0, 0, 0, 0, 1};  // The first two passes do not run: the third one does not want what they have drawn.
    EXPECT_EQ(cache_.plan_.stored, expected);

    g.graphics("Fourth").sample(color).keep();
    g.graphics("Late").depth(depth, Clear{}).color(screen, Keep{});
    (void)planOf(g);
    EXPECT_EQ(cache_.plan_.stored, (std::vector<u8>{0, 0, 0, 0, 1, 1, 0, 0, 1}));
}

// Sharing

TEST_F(PlanTest, OnlyImagesOfTheSameKindShareAndNeverAtTheSameTime) {
    Graph g{frame_, cache_};
    const auto pass = [&](const GraphImage& from, const GraphImage& to) { g.compute("Pass").sample(from).write(to).keep(); };
    const auto a = g.image("A", COLOR);
    const auto b = g.image("B", COLOR);
    const auto c = g.image("C", COLOR);
    const auto d = g.image("D", COLOR);
    const auto small = g.image("Small", {.format = COLOR.format, .extent = {32, 32}});
    const auto drawn = g.image("Drawn", COLOR);
    pass(g.import(*screen_), a);
    pass(a, b);
    pass(b, c);  // A is free.
    pass(c, d);  // B is free.
    pass(d, small);
    g.graphics("Draw").sample(small).color(drawn, Clear{}).keep();  // As a target it is made in another way.
    const auto& plan = planOf(g);
    const auto slot = [&](const GraphImage& image) { return plan.slot_of[image.index_]; };
    EXPECT_EQ(slot(c), slot(a));
    EXPECT_EQ(slot(d), slot(b));
    EXPECT_NE(slot(a), slot(b));
    EXPECT_EQ(plan.slots.size(), 5U);
}

// Mistakes

using PlanDeathTest = PlanTest;

TEST_F(PlanDeathTest, NamesWhoReadsWhatNobodyHasWritten) {
    Graph g{frame_, cache_};
    const auto image = g.image("Bloom", {.format = Fmt::RGBA8, .extent = {64, 64}, .mips = 3});
    const auto run = [&] { (void)planOf(g); };
    g.graphics("Up", 2).color(image.mip(1), Keep{}).keep();
    EXPECT_DEATH(run(), "pass 'Up 2' needs what is in 'Bloom mip 1'");
}

TEST_F(PlanDeathTest, NobodyGetsWhatAnotherImageHasLeftInItsPlace) {
    Graph g{frame_, cache_};
    const auto a = g.image("A", COLOR);
    g.graphics("DrawA").color(a, Clear{});
    g.graphics("LookA").sample(a).keep();
    g.graphics("DrawB").color(g.image("B", COLOR), Keep{}).keep();
    EXPECT_DEATH((void)planOf(g), "pass 'DrawB' needs what is in 'B'");
}

TEST_F(PlanDeathTest, ImportsWithoutContentAreEmptyToo) {
    const auto fresh = fakeImage("Fresh", COLOR, false);
    Graph g{frame_, cache_};
    g.compute("Read").sample(g.import(*fresh)).keep();
    EXPECT_DEATH((void)planOf(g), "pass 'Read' needs what is in 'Fresh'");
}

TEST_F(PlanDeathTest, NamesWhoReadsAndWritesTheSamePart) {
    Graph g{frame_, cache_};
    const auto screen = g.import(*screen_);
    g.compute("Blur").sample(screen).write(screen);
    EXPECT_DEATH((void)planOf(g), "pass 'Blur' writes 'Screen' and uses it once more");
}
