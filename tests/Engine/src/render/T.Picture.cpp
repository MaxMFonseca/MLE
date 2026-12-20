#include <gtest/gtest-spi.h>

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "EngineTest.h"
#include "World.h"
#include "mle/client/Client.h"
#include "mle/gpu/Gpu.h"
#include "mle/graph/Graph.h"
#include "mle/render/GamePass.h"
#include "mle/render/PacketQueue.h"
#include "mle/ui/UI.h"
#include "mle/utils/File.h"

/// What a game draws, from the layer to the pixels.

namespace {
using Pixel = std::array<u8, 4>;

/// Linear colors, and what they are in a picture
constexpr vec4f RED{1.0F, 0.0F, 0.0F, 1.0F};
constexpr Pixel RED_PIXEL{255, 0, 0, 255};
constexpr vec4f BLUE{0.0F, 0.0F, 1.0F, 1.0F};
constexpr Pixel BLUE_PIXEL{0, 0, 255, 255};

/// The value of a game in the packet
struct Paint {
    vec4f color{};
};

class PaintPass final : public GamePass {
  public:
    explicit PaintPass(vec4f color) :
        color_(color) {}

    void add(Graph& g, const FramePacket& packet, GraphImage target) override {
        MLE_ASSERT_THREAD(RENDER);
        ++pictures;
        extent = target.extent();
        const auto* paint = packet.find<Paint>();
        g.graphics("Paint").color(target, Clear{paint != nullptr ? paint->color : color_});
    }

    int pictures = 0;
    vec2u extent{};

  private:
    vec4f color_;
};

class PaintedLayer final : public Layer {
  public:
    using Draw = std::function<void(FramePacket&)>;
    explicit PaintedLayer(Draw draw) :
        draw_(std::move(draw)) {}

    void draw(FramePacket& packet) override { draw_(packet); }

  private:
    Draw draw_;
};

/// Shows an image as soon as it is there.
class ImagePass final : public GamePass {
  public:
    explicit ImagePass(ImageHnd image) :
        image_(std::move(image)) {}

    void add(Graph& g, const FramePacket& /*packet*/, GraphImage target) override {
        if (image_->ready()) {
            g.copy(g.import(*image_), target);
        }
    }

  private:
    ImageHnd image_;
};

/// Red grows to the right, green to the bottom, and blue is everywhere the same.
Bytes gradient(vec2u size) {
    Bytes ret;
    for (u32 y = 0; y < size.y; ++y) {
        for (u32 x = 0; x < size.x; ++x) {
            for (const u32 value : {60U, y * 255U / (size.y - 1), x * 255U / (size.x - 1), 255U}) {
                ret.push_back(as<u8>(value));
            }
        }
    }
    return ret;
}

class PictureTest : public EngineTest {
  protected:
    static void open(PaintedLayer::Draw draw) { EngineTest::open(std::make_unique<PaintedLayer>(std::move(draw))); }
};
}  // namespace

TEST_F(PictureTest, APlainColorIsRight) {
    PaintPass pass{{0.5F, 0.25F, 0.05F, 0.3F}};
    open([&](FramePacket& packet) { packet.draw(pass, PassPlace::BEFORE_UI); });
    frames(1);
    const Picture now = picture();
    ASSERT_EQ(now.extent, SIZE);
    for (const auto& [x, y] : {std::pair{0U, 0U}, std::pair{SIZE.x - 1, SIZE.y - 1}}) {
        EXPECT_EQ(now.at(x, y), (Pixel{188, 137, 63, 255}));
    }
    EXPECT_PICTURE("plain_color", 1);
    closeLayers();
}

TEST_F(PictureTest, PassesDrawInTheirOrder) {
    PaintPass before{BLUE};
    PaintPass after{RED};
    std::vector<std::pair<GamePass*, PassPlace>> passes{{&after, PassPlace::AFTER_UI}, {&before, PassPlace::BEFORE_UI}};
    open([&](FramePacket& packet) {
        for (const auto& [pass, place] : passes) {
            packet.draw(*pass, place);
        }
    });
    frames(1);
    EXPECT_EQ(picture().at(3, 3), RED_PIXEL) << "It lies over the UI";
    passes = {{&after, PassPlace::BEFORE_UI}, {&before, PassPlace::BEFORE_UI}};
    frames(1);
    EXPECT_EQ(picture().at(3, 3), BLUE_PIXEL) << "The last one lies over the first one";
    closeLayers();
}

TEST_F(PictureTest, TheUiLiesBetweenThem) {
    const Path file = testDir() / "game/test/hud.lua";
    std::filesystem::create_directories(file.parent_path());
    ASSERT_EQ(writeFileAtomic(file, R"(return ui.component(function() return { at = "top_left", width = 300, height = 200, background = "#FF0000" } end))"),
              Result::OK);
    std::ignore = World::takeChanged();
    PaintPass before{BLUE};
    PaintPass after{BLUE};
    bool is_covered = false;
    open([&](FramePacket& packet) {
        if (is_covered) {
            packet.draw(after, PassPlace::AFTER_UI);
        }
        packet.draw(before, PassPlace::BEFORE_UI);
    });
    std::optional<ui::ScreenHnd> screen = UI::i().open("test/hud");
    for (const vec2u size : {SIZE, SIZE * 3U}) {
        resize(size);
        frames(2);
        const vec2u end{glm::round(vec2f{300, 200} * UI::i().pixels())};
        EXPECT_EQ(picture().at(end.x - 1, end.y - 1), RED_PIXEL);
        EXPECT_EQ(picture().at(end.x, end.y - 1), BLUE_PIXEL);
        EXPECT_EQ(picture().at(end.x - 1, end.y), BLUE_PIXEL);
    }
    is_covered = true;
    frames(1);
    EXPECT_EQ(picture().at(0, 0), BLUE_PIXEL);
    is_covered = false;
    screen.reset();
    frames(2);
    EXPECT_EQ(picture().at(0, 0), BLUE_PIXEL);
    closeLayers();
    std::filesystem::remove_all(file.parent_path());
    std::ignore = World::takeChanged();
}

/// A packet uses the memory of an older one, and nothing else of it.
TEST_F(PictureTest, APassDrawsWithItsLayerAndTheValuesOfItsPacket) {
    PaintPass pass{BLUE};
    bool painted = true;
    open([&](FramePacket& packet) {
        packet.draw(pass, PassPlace::BEFORE_UI);
        if (std::exchange(painted, false)) {
            packet.add(Paint{RED});
        }
    });
    frames(1);
    EXPECT_EQ(picture().at(0, 0), RED_PIXEL);
    frames(9);
    EXPECT_EQ(picture().at(0, 0), BLUE_PIXEL);
    EXPECT_EQ(pass.pictures, 10);

    closeLayers();
    const int last = pass.pictures;
    frames(5);
    EXPECT_EQ(pass.pictures, last);
    EXPECT_NE(picture().at(0, 0), BLUE_PIXEL);
}

TEST_F(PictureTest, FitsTheWindow) {
    PaintPass pass{RED};
    vec2u seen{};
    open([&](FramePacket& packet) {
        packet.draw(pass, PassPlace::BEFORE_UI);
        seen = packet.window.size;
    });
    for (const vec2u size : {vec2u{1, 1}, vec2u{333, 77}, vec2u{1920, 1080}}) {
        resize(size);
        frames(1);
        EXPECT_EQ(picture().extent, size);
        EXPECT_EQ(picture().at(size.x - 1, size.y - 1), RED_PIXEL);
        EXPECT_EQ(pass.extent, size);
        EXPECT_EQ(seen, size);
    }
    // Nobody sees it, so nobody draws.
    resize({});
    const int pictures = pass.pictures;
    frames(3);
    EXPECT_EQ(pass.pictures, pictures);
    closeLayers();
}

/// The game goes on while nobody sees it, and its pass hears of everything at once.
TEST_F(PictureTest, WhatIsSentWhileTheWindowIsHiddenDoesNotPileUp) {
    class BurstPass final : public GamePass {
      public:
        void add(Graph& /*g*/, const FramePacket& packet, GraphImage /*target*/) override { receive(packet); }
        void skip(const FramePacket& packet) override { receive(packet); }

        PacketQueue<u64> bursts;
        int received = 0;

      private:
        void receive(const FramePacket& packet) {
            bursts.receive(packet, [&](u64 number, u64 /*step*/) {
                EXPECT_EQ(number, packet.number);
                ++received;
            });
        }
    };
    BurstPass pass;
    open([&](FramePacket& packet) {
        pass.bursts.send(packet.number);
        packet.draw(pass, PassPlace::BEFORE_UI);
    });
    for (const vec2u size : {SIZE, vec2u{}, SIZE}) {
        pass.received = 0;
        resize(size);
        frames(5);
        EXPECT_EQ(pass.received, 5);
    }
    closeLayers();
}

/// The layer is in no picture any more when its passes and images go.
TEST_F(PictureTest, ALayerMayOwnWhatItDraws) {
    class Owner final : public Layer {
      public:
        void draw(FramePacket& packet) override { packet.draw(pass_, PassPlace::BEFORE_UI); }

      private:
        ImagePass pass_{unwrap(Gpu::i().upload(ImageCI{.name = "Owned", .format = Fmt::BGRA8_SRGB, .extent = SIZE}, gradient(SIZE)))};
    };
    for (int i = 0; i < 5; ++i) {
        EngineTest::open(std::make_unique<Owner>());
        frames(2);
    }
    check(Gpu::i().waitUploads().error_or(Result::OK));
    frames(1);
    EXPECT_EQ(picture().at(SIZE.x - 1, 0), (Pixel{255, 0, 60, 255}));
}

TEST_F(PictureTest, FindsWhatIsDifferentAndWritesIt) {
    constexpr vec2u SMALL{32, 18};
    resize(SMALL);
    const auto show = [&](Bytes pixels) {
        const auto pass =
            std::make_shared<ImagePass>(unwrap(Gpu::i().upload(ImageCI{.name = "Gradient", .format = Fmt::BGRA8_SRGB, .extent = SMALL}, std::move(pixels))));
        check(Gpu::i().waitUploads().error_or(Result::OK));
        open([pass](FramePacket& packet) { packet.draw(*pass, PassPlace::BEFORE_UI); });
        frames(1);
    };
    show(gradient(SMALL));
    EXPECT_PICTURE("gradient", 0);

    Bytes other = gradient(SMALL);
    other[(5 * 4) + 1] += 3;
    show(other);
    EXPECT_PICTURE("gradient", 3);
    EXPECT_NONFATAL_FAILURE(EXPECT_PICTURE("gradient", 2), "1 of 576 pixels differ by more than 2, at most by 3 of 255");
    const auto is_there = [](const std::string& file) { return std::filesystem::exists(testDir() / "pictures" / file); };
    for (const auto* file : {"gradient.is.png", "gradient.should_be.png", "gradient.difference.png"}) {
        EXPECT_TRUE(is_there(file)) << file;
    }
    // What it writes is what it reads, so a new picture can be copied.
    EXPECT_TRUE(isPicture(picture(), testDir() / "pictures", "gradient.is", 0));

    EXPECT_NONFATAL_FAILURE(EXPECT_PICTURE("plain_color", 255), "has 32x18 pixels, and should have 640x360");
    EXPECT_NONFATAL_FAILURE(EXPECT_PICTURE("folder/not_there", 0), "There is no picture");
    EXPECT_TRUE(is_there("folder/not_there.is.png"));
}
