#include <algorithm>

#include "AssetsTest.h"
#include "mle/core/Allocations.h"

namespace {
constexpr vec4f WHITE{1};

/// Two squares of many triangles side by side, each with a color and a material of its own. Together they are 2 wide and 1 high.
Glb flag(const vec4f& left, const vec4f& right, u16 side = 2) {
    Glb glb;
    std::vector<std::string> primitives;
    for (const auto& [offset, color] : {std::pair{0.0F, left}, {1.0F, right}}) {
        std::vector<vec3f> positions;
        std::vector<u16> indices;
        for (u16 i = 0; i < side * side; ++i) {
            const vec2u at{i % side, i / side};
            positions.emplace_back(offset + (as<f32>(at.x) / as<f32>(side - 1)), as<f32>(at.y) / as<f32>(side - 1), 0.0F);
            if (at.x + 1 < side && at.y + 1 < side) {
                std::ranges::transform(std::array{0, 1, int{side}, 1, side + 1, int{side}}, std::back_inserter(indices), [&](int k) { return as<u16>(i + k); });
            }
        }
        const int material = glb.addMaterial(fmt::format(R"("name":"{}")", offset));
        primitives.push_back(Glb::primitive({{"POSITION", glb.addValues(positions)}, {"COLOR_0", glb.addValues(std::vector<vec4f>(positions.size(), color))}},
                                            glb.addValues(indices), fmt::format(R"(,"material":{})", material)));
    }
    glb.addMesh(primitives);
    glb.addNode(R"("name":"Flag","mesh":0)");
    return glb;
}

/// The left and the right half of a picture that shows all of a flag, as the scene would draw it
std::pair<vec4f, vec4f> draw(const ModelHnd& model) {
    const auto pipeline =
        Pipelines::i().add<DrawModelPC>(GraphicsCI{.name = "Model", .vert = "shaders/model.vert", .frag = "shaders/color.frag", .colors = {Fmt::RGBA16F}});
    const Canvas canvas{{8, 4}};
    canvas.draw([&](Commands& cmd) {
        const auto& geometry = model->geometry();
        const mat4f to_screen{vec4f{1, 0, 0, 0}, vec4f{0, 0, 0, 0}, vec4f{0, -2, 0, 0}, vec4f{-1, 1, 0.5F, 1}};  // z is up.
        cmd.bind(pipeline, {.to_screen = to_screen * geometry.to_model, .positions = geometry.positions, .attributes = geometry.attributes});
        cmd.indices(geometry.indices, 0, vk::IndexType::eUint16);
        for (const auto& submesh : geometry.mesh->submeshes) {
            const auto& lod = submesh.lods.front();
            cmd.drawIndexed(lod.indices, 1, geometry.first_index + lod.first_index, as<i32>(submesh.first_vertex));
        }
    });
    return {canvas.pixel({1, 1}), canvas.pixel({6, 2})};
}
}  // namespace

// First a box in its place, and then the flag. Every triangle finds its indices and its vertices.
TEST_F(AssetsTest, AModelIsDrawnWithItsGeometry) {
    writeModel("flag.glb", flag({1, 0, 0, 1}, {0, 1, 0, 1}));
    writeModel("other.glb", flag({0, 0, 1, 1}, {0, 0, 1, 1}, 5));
    tell();
    const auto other = Assets::i().model("other.glb");
    settle();
    std::optional<NoWorkers> nobody{std::in_place};
    const auto model = Assets::i().model("flag.glb");
    EXPECT_EQ(draw(model), std::pair(WHITE, WHITE));
    nobody.reset();
    settle();
    EXPECT_EQ(draw(model), std::pair(vec4f(1, 0, 0, 1), vec4f(0, 1, 0, 1)));
    EXPECT_EQ(draw(other), std::pair(vec4f(0, 0, 1, 1), vec4f(0, 0, 1, 1)));
}

// The vertices of one model come to where those of another one have been, while the card draws. Nobody ever sees the wrong ones.
TEST_F(AssetsTest, PlacesOfOldModelsAreUsedAgainWhileTheCardDraws) {
    constexpr int FLAGS = 4;
    const auto color = [](int i) { return vec4f{i % 2, i / 2 % 2, 1, 1}; };
    for (int i = 0; i < FLAGS; ++i) {
        writeModel(fmt::format("{}.glb", i), flag(color(i), color(i + 1), 60));
    }
    tell();
    ASSERT_EQ(Assets::i().memory_setting_.set(1), Result::OK);
    std::vector<u64> places;
    for (int i = 0; i < 40; ++i) {
        const int which = i * 7 % FLAGS;
        const auto model = Assets::i().model(fmt::format("{}.glb", which));
        settle();
        ASSERT_TRUE(model.ready());
        ASSERT_EQ(draw(model), std::pair(color(which), color(which + 1)));
        places.push_back(model->geometry().positions);
    }
    std::ranges::sort(places);
    const auto twice = std::ranges::unique(places);
    EXPECT_GT(twice.size(), 5U);
}

TEST_F(AssetsTest, FramesInWhichNothingArrivesNeedNoMemory) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "Only debug builds count.";
    }
    writePicture("red.png", RED);
    tell();
    const auto red = Assets::i().texture("red.png");
    settle();
    const auto allocations = [](const auto& f) {
        const u32 before = threadAllocations();
        f();
        return threadAllocations() - before;
    };
    for (int i = 0; i < 20; ++i) {  // Every ten frames it looks at the memory of the card.
        EXPECT_EQ(allocations([] { Assets::i().beginDrawing(); }), 0U);
        EXPECT_EQ(onMain([&] { return allocations([] { Assets::i().beginFrame(); }); }), 0U);
    }
}
