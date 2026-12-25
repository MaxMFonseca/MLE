#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "EngineTest.h"
#include "Glb.h"
#include "World.h"
#include "mle/assets/Assets.h"
#include "mle/client/Client.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"

namespace {
/// Files of the game of this program. No build has cooked them, so jobs have to do that first.
class GameFiles final {
  public:
    MLE_NO_COPY_MOVE(GameFiles)
    explicit GameFiles(int pictures) {
        std::filesystem::create_directories(testDir() / "game/zone");
        for (int i = 0; i < pictures; ++i) {
            names.push_back(fmt::format("zone/{}.png", i));
            EXPECT_EQ(writeFileAtomic(testDir() / "game" / names.back(), png({8, 8}, std::vector<vec4u8>(64, vec4u8{i, 0, 0, 255}))), Result::OK);
        }
    }
    ~GameFiles() {
        std::filesystem::remove_all(testDir() / "game/zone");
        std::ignore = World::takeChanged();
    }

    std::vector<std::string> names;
};

/// Has all pictures from the start on.
class ZoneLayer final : public Layer {
  public:
    ZoneLayer(std::vector<std::string> names, bool& is_right) :
        names_(std::move(names)),
        is_right_(is_right) {}

    Result load(Loading& loading) override {
        loading.step("Pictures", 0.5F);
        pictures_ = Assets::i().group(names_);
        loading.wait(pictures_);
        return Result::OK;
    }
    Result start() override {
        is_right_ = pictures_.progress() == 1.0F && pictures_.failed().empty() &&
                    std::ranges::all_of(names_, [](const auto& name) { return Assets::i().texture(name).ready(); });
        return Result::OK;
    }

  private:
    std::vector<std::string> names_;
    AssetGroup pictures_;
    bool& is_right_;
};

class LoadingAssets : public EngineTest {
  protected:
    /// Frames until f() says yes, and at most 20 seconds
    template <typename F>
    static bool framesUntil(const F& f) {
        for (const Stopwatch time; !f() && time.elapsedSec() < 20.0F;) {
            frames(1);
        }
        return f();
    }
};
}  // namespace

// The main loop brings what the jobs have loaded, and the layer before this one stays until everything is there.
TEST_F(LoadingAssets, ALayerStartsWithEverythingItHasWaitedFor) {
    const GameFiles files{20};
    std::ignore = World::takeChanged();
    bool is_right = false;
    Client::i().open(std::make_unique<ZoneLayer>(files.names, is_right));
    frames(1);
    f32 progress = 0.0F;
    EXPECT_TRUE(framesUntil([&] {
        const auto* const loading = Client::i().loading();
        if (loading != nullptr) {
            EXPECT_GE(loading->progress(), progress);
            progress = loading->progress();
        }
        return loading == nullptr;
    }));
    EXPECT_TRUE(is_right);
}

TEST(Loading, WhatItWaitsForIsTheRest) {
    Loading loading;
    loading.step("Pictures", 0.5F);
    EXPECT_EQ(loading.progress(), 0.5F);
    loading.wait({});  // An empty one is done.
    EXPECT_EQ(loading.progress(), 1.0F);
}

TEST_F(LoadingAssets, TheTestsCanOpenSuchALayerToo) {
    const GameFiles files{5};
    std::ignore = World::takeChanged();
    bool is_right = false;
    open(std::make_unique<ZoneLayer>(files.names, is_right));
    EXPECT_TRUE(is_right);
}

TEST_F(LoadingAssets, ALayerThatNobodyWantsAnyMoreWaitsForNothing) {
    const GameFiles files{20};
    std::ignore = World::takeChanged();
    bool is_right = false;
    Client::i().open(std::make_unique<ZoneLayer>(files.names, is_right));
    frames(1);
    open(std::make_unique<Layer>());
    EXPECT_FALSE(is_right);
}

TEST_F(LoadingAssets, AMaterialChangesInTheRunningGame) {
    const GameFiles files{0};
    const auto save = [](std::string_view code) {
        EXPECT_EQ(writeFileAtomic(testDir() / "game/zone/a.lua", code), Result::OK);
        World::look();
        World::look();
        frames(1);
    };
    save("return { roughness = 0.5 }");
    const auto material = Assets::i().material("zone/a");
    EXPECT_TRUE(framesUntil([&] { return material.ready(); }));
    EXPECT_EQ(material->look().roughness, 0.5F);
    save("return { roughness = 0.25 }");
    EXPECT_TRUE(framesUntil([&] { return material->look().roughness == 0.25F; }));
}
