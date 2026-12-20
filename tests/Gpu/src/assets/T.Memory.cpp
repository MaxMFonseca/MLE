#include <algorithm>
#include <array>

#include "AssetsTest.h"
#include "mle/utils/RNG.h"

using assets::Pool;

// Against a slow and simple list of what is taken
TEST(Pool, PlacesNeverOverlapAndAreUsedAgain) {
    constexpr u64 BUFFER = 1U << 20U;
    Pool pool{BUFFER};
    RNG rng{7};
    std::vector<std::pair<Pool::Place, u64>> places;
    u64 taken = 0;
    const auto give_back = [&](usize i) {
        taken -= places[i].second;
        Pool::giveBack(std::move(places[i].first), {});
        places.erase(places.begin() + as<isize>(i));
    };
    for (int round = 0; round < 3000; ++round) {
        if (taken < 3 * BUFFER && rng.rngu(0, 2) > 0) {
            const u64 size = rng.rngu(0, 200) == 0 ? BUFFER * 2 : rng.rngu(1, rng.rngu(0, 1) == 0 ? 100 : 100'000);
            auto place = unwrap(pool.take(size));
            ASSERT_EQ(place.address() % ADDRESS_ALIGNMENT, 0U);
            ASSERT_LE(place.offset + size, place.buffer().size());
            for (const auto& [other, other_size] : places) {
                ASSERT_TRUE(other.block != place.block || other.offset + other_size <= place.offset || place.offset + size <= other.offset);
            }
            taken += size;
            places.emplace_back(std::move(place), size);
        } else if (!places.empty()) {
            give_back(rng.rngu(0, places.size() - 1));
        }
        if (round % 50 == 0) {
            runFrame([](GpuFrame&) {});
            pool.trim();
        }
    }
    EXPECT_LE(pool.blocks_.size(), 12U) << "At most 3 MB were taken, and some pieces had twice the size of a buffer.";
    while (!places.empty()) {
        give_back(0);
    }
    runFrames();
    pool.trim();
    EXPECT_EQ(pool.blocks_.size(), 1U);
}

// Frames in flight still read it.
TEST(Pool, APlaceIsOnlyFreeAfterTheFramesThatCanUseIt) {
    Pool pool{100};
    runFrame([&](GpuFrame&) {
        auto place = unwrap(pool.take(100));
        Pool::giveBack(std::move(place), {});
    });
    const auto is_free = [&] {
        const usize before = pool.blocks_.size();
        auto place = unwrap(pool.take(100));
        const bool ret = pool.blocks_.size() == before;
        Pool::giveBack(std::move(place), {});
        return ret;
    };
    EXPECT_FALSE(is_free());
    runFrames();
    EXPECT_TRUE(is_free());
}

TEST_F(AssetsTest, UnusedOnesStayUntilTheMemoryIsNeeded) {
    auto& assets = Assets::i();
    ASSERT_EQ(assets.memory_setting_.set(1), Result::OK);
    const auto name = [](int i) { return fmt::format("{}.png", i); };
    for (int i = 0; i < 8; ++i) {
        writePicture(name(i), {i, 0, 0, 255}, {256, 256});  // 342 KB with its mips, so three of them fit.
    }
    tell();
    const auto is_there = [&](int i) { return assets.slots_.at(std::to_underlying(cook::Kind::TEXTURE)).contains(name(i)); };
    const auto load = [&](int i) {
        auto ret = assets.texture(name(i));
        settle();
        EXPECT_TRUE(ret.ready());
        return ret;
    };

    const auto kept = load(0);
    std::ignore = load(1);
    std::ignore = load(2);
    EXPECT_TRUE(is_there(1) && is_there(2)) << "There is enough memory.";
    {
        const auto again = assets.texture(name(1));
        EXPECT_TRUE(again.ready()) << "It has never gone.";
    }
    std::ignore = load(3);
    EXPECT_FALSE(is_there(2)) << "Nobody has used this one for the longest time.";
    EXPECT_TRUE(is_there(1) && is_there(3));
    std::ignore = load(4);
    std::ignore = load(5);
    EXPECT_FALSE(is_there(1) || is_there(3));
    EXPECT_TRUE(kept.ready());
    EXPECT_EQ(colorOf(kept), (vec4u8{0, 0, 0, 255}));

    // Everything in use stays, although it is too much. It is said once.
    const Log log;
    std::array<TextureHnd, 8> all;
    for (int i = 0; i < 8; ++i) {
        all.at(as<usize>(i)) = load(i);
    }
    EXPECT_TRUE(std::ranges::all_of(all, &TextureHnd::ready));
    EXPECT_GT(assets.memory().used, assets.memory().limit);
    EXPECT_EQ(count(log.text(), "assets.memory_mb"), 1U) << log.text();
    all = {};
    frame();
    EXPECT_LE(assets.memory().used, assets.memory().limit);
}

// The pictures of a model are unused for as long as the model.
TEST_F(AssetsTest, AnUnusedModelTakesItsPicturesAlong) {
    writeModel("orc.glb", orc(10, {400, 400}));  // Two pictures with 213 KB each
    writePicture("a.png", RED, {256, 256});      // 342 KB
    writePicture("b.png", GREEN, {256, 256});
    tell();
    auto& assets = Assets::i();
    ASSERT_EQ(assets.memory_setting_.set(1), Result::OK);
    const auto load = [](const auto& handle) {
        settle();
        EXPECT_TRUE(handle.ready());
    };
    load(assets.model("orc.glb"));
    load(assets.texture("a.png"));
    EXPECT_EQ(assets.slots_.at(std::to_underlying(cook::Kind::TEXTURE)).size(), 3U);
    load(assets.texture("b.png"));
    const auto& slots = assets.slots_.at(std::to_underlying(cook::Kind::TEXTURE));
    EXPECT_TRUE(slots.contains("a.png") && slots.contains("b.png")) << "They are newer.";
    EXPECT_TRUE(assets.slots_.at(std::to_underlying(cook::Kind::MESH)).empty());
}

// There is room again, so a picture is about to get larger. But nobody has it any more, and something else needs the memory first.
TEST_F(AssetsTest, APictureMayGoBeforeItGetsLargerAgain) {
    const auto cooked = writePicture("a.png", RED, {256, 256});
    tell();
    auto& assets = Assets::i();
    const u64 hash = cooked.part<cook::TextureInfo>()->hash;
    assets.skipped_[hash] = 1;
    {
        const auto small = assets.texture("a.png");
        settle();
        EXPECT_EQ(small->image().extent(), vec2u(128));
    }
    assets.frame_ = 10'000;
    assets.last_smaller_ = 1;
    assets.next_look_ = 0;
    {
        const NoWorkers nobody;
        onMain([&] { assets.beginFrame(); });
        EXPECT_EQ(assets.queue_.size(), 1U);
        EXPECT_TRUE(assets.unused_.empty()) << "Somebody works on it.";
        assets.dropUnused(0);
        EXPECT_EQ(assets.queue_.size(), 1U);
    }
    settle();
    const auto large = assets.texture("a.png");
    settle();
    EXPECT_TRUE(large.ready());
    EXPECT_EQ(large->image().extent(), vec2u(256));
}

TEST_F(AssetsTest, FreedMemoryIsUsedAgain) {
    auto& assets = Assets::i();
    constexpr u64 MB = 1U << 20U;
    ASSERT_EQ(assets.memory_setting_.set(4), Result::OK);
    constexpr int FILES = 40;
    RNG rng{3};
    u64 largest = 0;
    for (int i = 0; i < FILES; ++i) {
        const auto picture = writePicture(fmt::format("{}.png", i), {i, 1, 0, 255}, {rng.rngu(1, 500), rng.rngu(1, 500)});
        const auto model = writeModel(fmt::format("{}.glb", i), orc(as<u16>(rng.rngu(3, 100)), {4, 4}));
        largest = std::max({largest, as<u64>(picture.bytes.size()), as<u64>(model.bytes.size())});
    }
    tell();
    const u64 before = usedOnCard();
    for (int i = 0; i < 1000; ++i) {
        const auto file = rng.rngu(0, FILES - 1);
        const auto picture = i % 2 == 0 ? assets.texture(fmt::format("{}.png", file)) : TextureHnd{};
        const auto model = i % 2 == 1 ? assets.model(fmt::format("{}.glb", file)) : ModelHnd{};
        waitForJobs();
        frame();
        ASSERT_LE(assets.memory().used, 4 * MB + largest);
        // Two frames in flight, each with something that went during it.
        ASSERT_LE(Gpu::i().memory().used, before + (4 * MB) + (largest * (FRAMES_IN_FLIGHT + 2)));
    }
    settle();
    ASSERT_EQ(assets.memory_setting_.set(1), Result::OK);
    frame();
    EXPECT_LE(assets.memory().used, MB);
}

// Everything goes on with a stand-in.
TEST_F(AssetsTest, ACardThatCannotTakeSomethingIsNoEnd) {
    writeModel("orc.glb", orc());
    writePicture("red.png", RED, {64, 64});
    tell();
    auto& card = Gpu::i().card_;
    const auto sizes = std::pair{card.props.limits.maxImageDimension2D, card.props13.maxBufferSize};
    auto& assets = Assets::i();
    assets.pool_.buffer_size_ = 100;  // The next model needs a new buffer.
    {
        auto filler = unwrap(assets.pool_.take((u64{64} << 20U) - 10'000));
        card.props.limits.maxImageDimension2D = 32;
        card.props13.maxBufferSize = 100;
        const Log log;
        const auto model = assets.model("orc.glb");
        const auto red = assets.texture("red.png");
        settle();
        EXPECT_EQ(model.state(), AssetState::FAILED);
        EXPECT_EQ(red.state(), AssetState::FAILED);
        EXPECT_EQ(red->size(), vec2u(64)) << "The facts are known.";
        EXPECT_EQ(colorOf(red), MAGENTA);
        EXPECT_TRUE(log.text().contains("red.png: the graphics card cannot take this")) << log.text();
        EXPECT_EQ(assets.memory().used, 0U);
        Pool::giveBack(std::move(filler), {});
    }
    std::tie(card.props.limits.maxImageDimension2D, card.props13.maxBufferSize) = sizes;
    EXPECT_TRUE(assets.on_card_.empty());
}

// A layer that forgets to go before the engine
TEST_F(AssetsTest, HandlesMayOutliveTheService) {
    writeModel("orc.glb", orc());
    tell();
    auto model = Assets::i().model("orc.glb#Orc");
    auto wrong = Assets::i().texture("nothing.png");
    auto loading = Assets::i().clip("orc.glb#Bow");
    settle();
    const auto still_loading = Assets::i().texture("orc.glb#baseColor");
    const auto max = model->bounds().max();
    {
        const Log log;
        assets_.reset();
        EXPECT_TRUE(log.text().contains("orc.glb#Orc")) << log.text();
        EXPECT_TRUE(log.text().contains("orc.glb#Bow")) << log.text();
    }
    auto copy = model;
    model = {};
    EXPECT_EQ(copy->bounds().max(), max);
    assets_.emplace();
    copy = {};  // The next service has nothing to do with it.
    EXPECT_TRUE(Assets::i().unused_.empty());
    wrong = Assets::i().texture("nothing.png");
    EXPECT_EQ(wrong.state(), AssetState::LOADING);
    settle();
}

// The player closes the game during a loading screen.
TEST_F(AssetsTest, CanStopAtAnyMoment) {
    std::vector<std::string> names;
    for (int i = 0; i < 20; ++i) {
        names.push_back(fmt::format("{}.png", i));
        writePicture(names.back(), {i, 0, 0, 255}, {200, 200});
        names.push_back(fmt::format("{}.glb", i));
        writeModel(names.back(), orc(as<u16>(5 + i), {8, 8}));
    }
    tell();
    const u64 before = usedOnCard();
    for (int i = 0; i < 40; ++i) {
        {
            const auto group = Assets::i().group(names);
            const auto model = Assets::i().model("3.glb", {.urgent = true});
            for (int k = 0; k < i % 8; ++k) {
                frame();
            }
        }
        assets_.reset();
        assets_.emplace();
    }
    EXPECT_EQ(usedOnCard(), before);
}

// The last frame may still draw it.
TEST_F(AssetsTest, WhatIsDrawnStaysUntilTheCardIsDone) {
    auto& assets = Assets::i();
    writePicture("red.png", RED, {512, 512});
    writePicture("green.png", GREEN, {512, 512});
    tell();
    ASSERT_EQ(assets.memory_setting_.set(1), Result::OK);
    const auto pipeline = Pipelines::i().add<ProbePC>(ComputeCI{.name = "Probe", .shader = "shaders/probe.comp"});
    std::ignore = pipeline.waitReady();
    for (int i = 0; i < 20; ++i) {
        auto red = assets.texture("red.png");
        settle();
        const auto result = unwrap(Gpu::i().create(BufferCI{.name = "Color", .size = sizeof(vec4f)}));
        Brake brake;
        const auto stop = brake.wait();
        runFrame(
            [&](GpuFrame& gpu_frame) {
                assets.beginDrawing();
                const auto probe = gpu_frame.alloc<Probe>();
                *probe.cpu = {.image = red->tex(), .how = READ_2D, .smp = NEAREST_CLAMP, .mip = 0, .at = {0.5F, 0.5F, 0, 0}};
                Commands cmd{gpu_frame.cmd()};
                cmd.bind(pipeline, {.probes = probe.gpu, .results = result->address(), .first = 0, .count = 1});
                cmd.dispatch({1, 1, 1});
                red = {};
            },
            {&stop, 1});
        const auto green = assets.texture("green.png");  // Takes its place in the memory.
        onMain([&] { assets.beginFrame(); });
        EXPECT_FALSE(assets.slots_.at(std::to_underlying(cook::Kind::TEXTURE)).contains("red.png"));
        brake.release();
        EXPECT_EQ(readValues<vec4f>(*result).front(), vec4f(1, 0, 0, 1));
    }
}

namespace {
/// A card with little memory, for everything that is made until the end of the scope. All of that has to be gone then.
class SmallCard final {
  public:
    MLE_NO_COPY_MOVE(SmallCard)
    explicit SmallCard(u64 bytes) :
        real_(Gpu::i().allocator_) {
        for (u32 i = 0; i < FRAMES_IN_FLIGHT; ++i) {  // Frames keep their memory.
            runFrame([](GpuFrame& frame) { std::ignore = frame.alloc<u8>(usize{4} << 20U); });
        }
        runFrames();
        VmaVulkanFunctions functions{};
        functions.vkGetInstanceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr;
        functions.vkGetDeviceProcAddr = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr;
        std::array<VkDeviceSize, VK_MAX_MEMORY_HEAPS> limits{};
        limits.fill(bytes);
        VmaAllocatorCreateInfo info{};
        info.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
        info.physicalDevice = Gpu::i().card().vk;
        info.device = Gpu::i().device();
        info.pVulkanFunctions = &functions;
        info.pHeapSizeLimit = limits.data();
        info.instance = Gpu::i().instance();
        info.vulkanApiVersion = vk::ApiVersion13;
        check(vk::Result{vmaCreateAllocator(&info, &Gpu::i().allocator_)});
    }
    ~SmallCard() {
        runFrames();
        runFrames();
        vmaDestroyAllocator(std::exchange(Gpu::i().allocator_, real_));
    }

  private:
    VmaAllocator real_;
};

/// Takes everything that is left.
std::vector<ImageHnd> fillCard() {
    runFrames();  // What is on its way out would leave a gap later.
    runFrames();
    const Log log;  // Each of these ends with a message.
    std::vector<ImageHnd> ret;
    for (u32 size = 1024; size >= 16; size /= 2) {
        while (auto image_r = Gpu::i().create(ImageCI{.name = "Filler", .format = Fmt::RGBA8, .extent = vec2u{size}})) {
            ret.push_back(std::move(*image_r));
        }
    }
    return ret;
}

/// Everything else needs memory, also runFrames(). So this comes first.
void giveBack(std::vector<ImageHnd>& filler) {
    filler.clear();
    for (u32 i = 0; i <= FRAMES_IN_FLIGHT; ++i) {
        runFrame([](GpuFrame&) {});
    }
}
}  // namespace

// First what nobody looks at gets smaller, and never too much of it. Everything stays there, and gets large again later.
TEST_F(AssetsTest, PicturesGetSmallerWhenTheCardIsFull) {
    constexpr int PICTURES = 18;
    constexpr u32 SIZE = 1024;  // 5.6 MB with its mips
    for (int i = 0; i < PICTURES; ++i) {
        writePicture(fmt::format("{}.png", i), {SIZE, SIZE}, [i](vec2u) { return vec4u8{i * 10, 0, 0, 255}; });
    }
    files_.write("materials/sign.lua", R"(return { base_color = "1.png" })");
    tell();
    assets_.reset();
    {
        // 64 MB are for models, and there is place for about 10 pictures.
        const SmallCard card{u64{160} << 20U};
        assets_.emplace();
        auto& assets = Assets::i();
        const Log log;
        const auto kept = assets.texture("0.png");
        const auto material = assets.material("materials/sign");
        settle();
        std::vector<TextureHnd> others;
        const auto draw = [&](int frames) {
            for (int i = 0; i < frames; ++i) {
                frame([&](GpuFrame&) { std::ignore = std::pair{kept->tex(), material->index()}; });
            }
        };
        for (int i = 2; i < PICTURES; ++i) {
            others.push_back(assets.texture(fmt::format("{}.png", i)));
            while (!others.back().ready() || !assets.no_room_.empty()) {
                waitForJobs();
                draw(1);
            }
            draw(100);
        }
        draw(300);
        EXPECT_EQ(kept->image().extent(), vec2u(SIZE)) << "It is on the screen.";
        const auto first = assets.texture("1.png");
        EXPECT_EQ(first->image().extent(), vec2u(SIZE)) << "This one too, in a material.";
        u32 smaller = 0;
        for (int i = 2; i < PICTURES; ++i) {
            const auto& other = others[as<usize>(i - 2)];
            smaller += other->image().extent().x < SIZE ? 1U : 0U;
            EXPECT_EQ(other->size(), vec2u(SIZE)) << "The facts are the same.";
            EXPECT_GE(other->image().extent().x, SIZE / 2) << "One step for each is enough.";
            EXPECT_EQ(colorOf(other), (vec4u8{i * 10, 0, 0, 255}));
        }
        EXPECT_GE(smaller, 3U);
        for (usize i = others.size() - 3; i < others.size(); ++i) {
            EXPECT_EQ(others[i]->image().extent().x, SIZE) << "The older ones have gone first.";
        }
        EXPECT_EQ(count(log.text(), "The memory of the graphics card is full"), 1U);
        EXPECT_EQ(count(log.text(), "does not fit"), 0U) << log.text();

        // The next zone needs less.
        others.resize(2);
        assets.last_smaller_ = 1;
        const auto is_large = [](const TextureHnd& other) { return other->image().extent().x == SIZE; };
        for (int i = 0; i < 5000 && !assets.skipped_.empty(); ++i) {
            ASSERT_EQ(assets.memory_setting_.set(20), Result::OK);  // Then the unused ones go.
            waitForJobs();
            draw(1);
        }
        EXPECT_TRUE(assets.skipped_.empty());
        settle();
        EXPECT_TRUE(std::ranges::all_of(others, is_large));
        others.clear();
        assets_.reset();
    }
}

// Somebody else has taken the very last piece. Then a picture has to go before it can come back smaller.
TEST_F(AssetsTest, ThereIsAWayOutWhenNothingIsLeft) {
    writePicture("old.png", RED, {1024, 1024});
    writePicture("new.png", GREEN, {256, 256});
    tell();
    assets_.reset();
    {
        const SmallCard card{u64{100} << 20U};
        assets_.emplace();
        const auto old = Assets::i().texture("old.png");
        settle();
        auto filler = fillCard();
        const auto next = Assets::i().texture("new.png");
        settle();
        settle();
        EXPECT_TRUE(next.ready());
        EXPECT_TRUE(old.ready());
        EXPECT_LT(old->image().extent().x, 1024U);
        giveBack(filler);  // Looking at them needs memory too.
        EXPECT_EQ(colorOf(next), GREEN);
        EXPECT_EQ(colorOf(old), RED);
        assets_.reset();
    }
}

// Nobody waits for memory, but there is less of it than before. The only picture has to go before it can come back smaller.
TEST_F(AssetsTest, TheLastPictureGetsSmallerToo) {
    writePicture("old.png", RED, {1024, 1024});
    tell();
    assets_.reset();
    {
        const SmallCard card{u64{100} << 20U};
        assets_.emplace();
        const auto old = Assets::i().texture("old.png");
        settle();
        const Log log;
        auto filler = fillCard();
        for (int i = 0; i < 300; ++i) {
            waitForJobs();
            frame();
            EXPECT_TRUE(!old.ready() || old->image().extent().x > 8U) << "The stand-in is not ready.";
        }
        EXPECT_TRUE(old.ready());
        EXPECT_LT(old->image().extent().x, 1024U);
        EXPECT_EQ(count(log.text(), "does not fit"), 0U) << log.text();
        giveBack(filler);
        assets_.reset();
    }
}

// It is on its way with a smaller size while somebody else asks for memory. Both have to wait for the same room.
TEST_F(AssetsTest, WhoeverAsksMeanwhileGetsItsMemoryToo) {
    const auto cooked = writePicture("old.png", RED, {1024, 1024});
    writePicture("new.png", GREEN, {256, 256});
    tell();
    assets_.reset();
    {
        const SmallCard card{u64{160} << 20U};
        assets_.emplace();
        auto& assets = Assets::i();
        const auto old = assets.texture("old.png");
        settle();
        ASSERT_EQ(old->image().extent().x, 1024U);
        auto filler = fillCard();
        const Log log;
        TextureHnd next;
        {
            const NoWorkers nobody;
            next = assets.texture("new.png");
            const std::scoped_lock lock{assets.mutex_};
            assets.skipped_[cooked.part<cook::TextureInfo>()->hash] = 1;
            assets.loadLater(*old.slot_);
            assets.no_room_.assign(assets.queue_.begin(), assets.queue_.end());  // Both have tried it already.
            assets.queue_.clear();
            assets.has_made_room_ = false;
        }
        for (int i = 0; i < 300; ++i) {
            waitForJobs();
            frame();
        }
        EXPECT_TRUE(next.ready());
        EXPECT_TRUE(old.ready());
        EXPECT_EQ(count(log.text(), "does not fit"), 0U) << log.text();
        giveBack(filler);
        assets_.reset();
    }
}

// There was room for the large one, but somebody else was faster.
TEST_F(AssetsTest, APictureThatCannotGetLargerStaysAsItIs) {
    const auto cooked = writePicture("a.png", RED, {1024, 1024});
    writePicture("same.png", RED, {1024, 1024});
    writePicture("b.png", GREEN, {512, 512});
    tell();
    assets_.reset();
    {
        const SmallCard card{u64{100} << 20U};
        assets_.emplace();
        auto& assets = Assets::i();
        const u64 hash = cooked.part<cook::TextureInfo>()->hash;
        assets.skipped_[hash] = 1;
        assets.last_smaller_ = 1;
        const auto a = assets.texture("a.png");
        const auto same = assets.texture("same.png");
        const auto b = assets.texture("b.png");
        settle();
        auto filler = fillCard();
        const Log log;
        {
            const std::scoped_lock lock{assets.mutex_};
            assets.skipped_.clear();
            assets.loadLater(*a.slot_);
            assets.loadLater(*same.slot_);
        }
        assets.next_look_ = max<u64>();  // The card is full, which is not what this is about.
        assets.startLoading();
        for (int i = 0; i < 20; ++i) {
            waitForJobs();
            frame();
        }
        EXPECT_EQ(a->image().extent().x, 512U);
        EXPECT_TRUE(a.ready());
        EXPECT_TRUE(same.ready());
        EXPECT_TRUE(assets.no_room_.empty());
        EXPECT_EQ(b->image().extent().x, 512U);
        EXPECT_EQ(assets.skipped_[hash], 1U);
        EXPECT_EQ(count(log.text(), "does not fit"), 0U) << log.text();
        giveBack(filler);
        assets_.reset();
    }
}

// The file of a picture is gone, so it cannot come back smaller. Another one has to do it.
TEST_F(AssetsTest, APictureWithoutAFileStaysAsItIs) {
    writePicture("gone.png", BLUE, {1024, 1024});
    writePicture("old.png", RED, {1024, 512});
    writePicture("new.png", GREEN, {256, 256});
    tell();
    assets_.reset();
    {
        const SmallCard card{u64{140} << 20U};
        assets_.emplace();
        const auto gone = Assets::i().texture("gone.png");
        settle();
        const auto old = Assets::i().texture("old.png");
        settle();
        files_.remove("gone.png.cooked");
        tell();
        settle();
        ASSERT_TRUE(gone.ready()) << "The last good one stays.";
        ASSERT_EQ(gone->image().extent().x, 1024U);
        auto filler = fillCard();
        const auto next = Assets::i().texture("new.png");
        for (int i = 0; i < 300 && !next.ready(); ++i) {
            waitForJobs();
            frame([&](GpuFrame&) { std::ignore = old->tex(); });  // So the other one would always be the first to get smaller.
        }
        EXPECT_TRUE(next.ready());
        EXPECT_TRUE(gone.ready());
        EXPECT_EQ(gone->image().extent().x, 1024U);
        EXPECT_LT(old->image().extent().x, 1024U);
        giveBack(filler);
        assets_.reset();
    }
}

// There is not enough for one more buffer with the usual size, but for the few bytes that somebody wants.
TEST_F(AssetsTest, SmallModelsNeedOnlyALittleMemory) {
    const SmallCard card{u64{40} << 20U};
    Pool pool{u64{64} << 20U};
    {
        const Log log;
        auto place_r = pool.take(5'000);
        ASSERT_TRUE(place_r.has_value());
        EXPECT_EQ(place_r->buffer().size(), 5'000U);
        Pool::giveBack(std::move(*place_r), {});
        EXPECT_FALSE(pool.take(u64{50} << 20U).has_value());
    }
    runFrames();
}

// One that is larger than all of the memory. The others stay as they are, or get smaller, but the game goes on.
TEST_F(AssetsTest, WhatNeverFitsFailsInTheEnd) {
    writePicture("large.png", RED, {3072, 3072});
    writePicture("small.png", GREEN, {128, 128});
    writeModel("orc.glb", orc(120));
    tell();
    assets_.reset();
    {
        const SmallCard card{u64{40} << 20U};  // Many cards also take memory of the computer, and there is just as little of it.
        assets_.emplace();
        const Log log;
        {
            const auto small = Assets::i().texture("small.png");
            settle();
            const auto large = Assets::i().texture("large.png");
            Assets::i().on_its_way_ += 1;  // What has not arrived yet cannot get smaller either.
            for (int i = 0; i < 50; ++i) {
                waitForJobs();
                frame();
            }
            EXPECT_EQ(large.state(), AssetState::LOADING);
            Assets::i().on_its_way_ -= 1;
            settle();
            EXPECT_EQ(large.state(), AssetState::FAILED);
            EXPECT_EQ(large->size(), vec2u(3072)) << "The facts are known.";
            EXPECT_EQ(count(log.text(), "large.png does not fit into the memory of the graphics card"), 1U) << log.text();
            EXPECT_TRUE(small.ready());
            EXPECT_EQ(colorOf(small), GREEN);

            // Somebody asks for it again and again. The others still get large again.
            for (int i = 0; i < 6; ++i) {
                Assets::i().frame_ += 1000;
                std::ignore = Assets::i().texture("large.png");
                for (int k = 0; k < 30; ++k) {
                    waitForJobs();
                    frame();
                }
                EXPECT_TRUE(i == 0 || small->image().extent().x == 128) << i;
            }
            EXPECT_EQ(count(log.text(), "large.png does not fit"), 1U) << log.text();

            // A model whose pictures would fit
            auto filler = fillCard();
            const auto model = Assets::i().model("orc.glb");
            settle();
            EXPECT_EQ(model.state(), AssetState::FAILED);
            EXPECT_EQ(count(log.text(), "orc.glb does not fit into the memory of the graphics card"), 1U) << log.text();
            giveBack(filler);

            // There is room again. Whoever still has a handle does not have to ask once more.
            Assets::i().frame_ += 1000;
            for (int i = 0; i < 300 && !model.ready(); ++i) {
                waitForJobs();
                frame();
            }
            EXPECT_TRUE(model.ready());
        }
        assets_.reset();
    }
}

TEST_F(AssetsTest, TheListSaysWhatIsLoaded) {
    writeModel("orc.glb", orc());
    writePicture("icons/red.png", RED);
    tell();
    const std::vector orcs(2, Assets::i().model("orc.glb#Orc"));
    const auto red = Assets::i().texture("icons/red.png");
    const auto wrong = Assets::i().texture("icons/blue.png");
    settle();
    const Log log;
    Assets::i().print("");
    Assets::i().print("icons");
    const auto text = log.text();
    EXPECT_TRUE(text.contains(", handles: 2, first asked for by T.Memory.cpp:")) << text;
    EXPECT_TRUE(text.contains("orc.glb#Skin: material, ready, 0 B, handles: 1, first asked for by orc.glb#Orc")) << text;
    EXPECT_TRUE(text.contains("orc.glb#baseColor: texture, ready, ")) << text;
    EXPECT_EQ(count(text, "icons/blue.png: texture, failed"), 2U) << text;
    EXPECT_EQ(count(text, "icons/red.png: texture, ready, 1 KB, handles: 1,"), 2U) << text;
    EXPECT_EQ(count(text, "orc.glb#Orc: mesh, ready"), 1U) << text;
}
