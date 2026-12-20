#include <filesystem>
#include <functional>
#include <memory>
#include <utility>

#include "EngineTest.h"
#include "Glb.h"
#include "World.h"
#include "mle/core/Console.h"
#include "mle/scene/Scene.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"

/// A game with a world: from its files to the pixels in the window.

namespace {
class WorldLayer final : public Layer {
  public:
    explicit WorldLayer(std::function<void(SceneView&)> view) :
        view_(std::move(view)) {}

    void draw(FramePacket& packet) override {
        view_(packet.reuse<SceneView>());
        packet.draw(scene_, PassPlace::BEFORE_UI);
    }

  private:
    std::function<void(SceneView&)> view_;
    Scene scene_;
};

class SceneInTheGame : public EngineTest {
  public:
    SceneInTheGame() {
        std::filesystem::create_directories(testDir() / "game/world");
        const auto write = [](const char* name, std::string_view material) {
            EXPECT_EQ(writeFileAtomic(testDir() / "game/world" / name, cube(material).bytes()), Result::OK);
        };
        write("stone.glb", R"("name":"Stone","pbrMetallicRoughness":{"baseColorFactor":[0.5,0.5,0.55,1],"metallicFactor":0,"roughnessFactor":0.9})");
        write("flame.glb", R"("name":"Flame","emissiveFactor":[1,0.4,0.1],"extensions":{"KHR_materials_emissive_strength":{"emissiveStrength":20}},
            "pbrMetallicRoughness":{"baseColorFactor":[0,0,0,1],"metallicFactor":0})");
        std::ignore = World::takeChanged();
    }
    ~SceneInTheGame() override {
        std::filesystem::remove_all(testDir() / "game/world");
        std::ignore = World::takeChanged();
    }

    /// Ground, a wall, and a flame that lights both. In the night, so nothing else does.
    static void fill(SceneView& view, vec3f flame) {
        const auto stone = Assets::i().model("world/stone.glb");
        const auto box = [&](const ModelHnd& model, vec3f pos, vec3f size) -> SceneModel& {
            return view.models.emplace_back(SceneModel{.model = model, .place = cook::Transform{.position = pos, .scale = size}});
        };
        view.camera = Camera::lookAt({0, -10, 16}, {0, 0, 0});
        view.models.clear();
        box(stone, {0, 0, -1}, {30, 30, 1}).is_ground = true;
        box(stone, {0, 1.5F, 1}, {3, 0.4F, 1});
        box(Assets::i().model("world/flame.glb"), flame, vec3f{0.3F}).occluder = OCCLUDER_NORMAL;
        view.day = {.sun_power = 0.0F, .sky_color = Color{"#4060a0"}, .sky_power = 0.02F};
    }
    static void waitForModels() {
        const auto stone = Assets::i().model("world/stone.glb");
        const auto flame = Assets::i().model("world/flame.glb");
        for (const Stopwatch time; !(stone.ready() && flame.ready()) && time.elapsedSec() < 20.0F;) {
            frames(1);
        }
        ASSERT_TRUE(stone.ready() && flame.ready());
        frames(2);
    }
    static u32 brightness(vec3f pos) {
        const Picture now = picture();
        const vec2f size{now.extent};
        const vec2u at{Camera::lookAt({0, -10, 16}, {0, 0, 0}).project(pos, size).value_or(vec2f{0.0F})};
        const auto pixel = now.at(at.x, at.y);
        return pixel[0] + pixel[1] + pixel[2];
    }
};
}  // namespace

TEST_F(SceneInTheGame, AFlameLightsTheRoomInFrontOfTheWallOnly) {
    open(std::make_unique<WorldLayer>([](SceneView& view) { fill(view, {0, -0.5F, 1}); }));
    waitForModels();
    const u32 front = brightness({0, -2.5F, 0});
    const u32 behind = brightness({0, 5, 0});
    EXPECT_GT(front, 150U);
    EXPECT_LT(behind * 3, front);

    // The window can have any size, and the inner picture another one.
    auto* scale = Console::i().find("gfx.scale");
    ASSERT_EQ(scale->setFromString("0.5"), Result::OK);
    for (const vec2u size : {vec2u{900, 500}, vec2u{333, 700}, vec2u{30, 20}, vec2u{0, 0}, SIZE}) {
        resize(size);
        frames(2);
    }
    EXPECT_NEAR(as<f32>(brightness({0, -2.5F, 0})), as<f32>(front), 12.0F);
    scale->reset();
}

// It is where the packet says, and there is no world without one.
TEST_F(SceneInTheGame, EachPictureShowsTheNewestPacket) {
    vec3f flame{-3, -2, 1};
    vec3f way{0.0F};
    f32 exposure = 1.0F;
    Fog fog;
    open(std::make_unique<WorldLayer>([&](SceneView& view) {
        fill(view, flame - way);
        auto& place = view.models.back().place;
        place.move({.position = flame + way, .scale = place.now.scale});
        view.exposure = exposure;
        view.fog = fog;
    }));
    waitForModels();
    EXPECT_GT(brightness(flame), brightness({3, -2, 1}));
    flame.x = 3;
    frames(2);
    EXPECT_GT(brightness(flame), brightness({-3, -2, 1}));

    // Half of the time to the next step is over, so it is in the middle of its way.
    way = {4, 0, 0};
    Client::i().clock().setSpeed(0.25F);
    frames(5);
    EXPECT_GT(brightness(flame), brightness(flame + way));
    EXPECT_GT(brightness(flame), brightness(flame - way));
    Client::i().clock().setSpeed(1.0F);

    const vec3f ground{0, -4, 0};
    const u32 clear = brightness(ground);
    EXPECT_GT(clear, 60U);
    fog = {.color = Color::BLACK, .density = 1.0F, .height = 3.0F};
    frames(2);
    EXPECT_LT(brightness(ground) * 3, clear);
    fog = {};
    exposure = 0.0F;
    frames(2);
    EXPECT_EQ(brightness(ground), 0U);
    closeLayers();
}
