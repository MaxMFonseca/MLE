#include <algorithm>
#include <array>
#include <bit>
#include <span>

#include "AssetsTest.h"

namespace {
/// A square with a picture, that needs a pipeline of its own
Glb leaf(vec4u8 color, vec2u size = {16, 16}) {
    Glb glb;
    glb.addPicture(png(size, std::vector<vec4u8>(usize{size.x} * size.y, color)));
    glb.addMaterial(R"("name":"Leaf","alphaMode":"MASK","alphaCutoff":0.25,"doubleSided":true,"emissiveFactor":[0,0.5,0],
        "pbrMetallicRoughness":{"baseColorTexture":{"index":0},"baseColorFactor":[1,1,0.5,1],"metallicFactor":0.75,"roughnessFactor":0.5})");
    glb.addMaterial(R"("name":"Stem")");
    const auto corners = glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}});
    const auto uvs = glb.addValues(std::vector<vec2f>{{0, 0}, {1, 0}, {1, 1}});
    const auto primitive = [&](std::string_view material) { return Glb::primitive({{"POSITION", corners}, {"TEXCOORD_0", uvs}}, -1, material); };
    glb.addMesh({primitive(R"(,"material":0)"), primitive(R"(,"material":1)"), primitive("")});
    glb.addNode(R"("name":"Leaf","mesh":0)");
    return glb;
}

vec3f linear(const vec3f& color) {
    return vec3f{Color{color}.toLinear()};
}

constexpr auto WISP = R"(return {
    shader = "surfaces/wisp.glsl",
    parameters = {
        noise = { type = "picture" },
        a_mask = { type = "picture", default = "blue.png" },
        glow = { type = "number", default = 2 },
        inner = { type = "color", default = "#FF0000" },
    },
})";
}  // namespace

// The scene draws a model with these, and never asks whether something is still loading.
TEST_F(AssetsTest, AModelBringsItsMaterials) {
    writeModel("leaf.glb", leaf(RED, {256, 256}));
    tell();
    std::optional<NoWorkers> nobody{std::in_place};
    const auto model = Assets::i().model("leaf.glb");
    const auto shown = [&](usize submesh) {
        return seen([&, submesh]() -> const Material& { return model->material(model->geometry().mesh->submeshes.at(submesh).material); });
    };
    EXPECT_EQ(toBytes(shown(0).color), GREY);
    nobody.reset();
    while (!model.ready()) {
        const auto color = toBytes(shown(0).color);
        EXPECT_TRUE(isLike(color, model.ready() ? RED : GREY)) << "Never without its picture";
    }
    const auto leaf_look = shown(0);
    EXPECT_TRUE(isLike(toBytes(leaf_look.color), RED));
    EXPECT_EQ(leaf_look.emission, vec3f(0, 0.5F, 0));
    EXPECT_EQ(leaf_look.metallic, 0.75F);
    EXPECT_EQ(leaf_look.roughness, 0.5F);
    EXPECT_EQ(leaf_look.cutoff, 0.25F);
    EXPECT_EQ(leaf_look.flags, 0U);
    EXPECT_EQ(shown(1).roughness, 1.0F);
    EXPECT_EQ(shown(1).metallic, 1.0F) << "So glTF wants it.";
    EXPECT_EQ(shown(1).cutoff, 0.0F);
    EXPECT_EQ(shown(2).metallic, 0.0F) << "Without a material it is white.";

    const auto number = model->findMaterial("Leaf").value();
    frame([&](GpuFrame&) {
        const auto& look = model->material(number).look();
        EXPECT_EQ(look.alpha, MaterialLook::Alpha::MASK);
        EXPECT_TRUE(look.both_sides);
        EXPECT_EQ(look.pictures[MaterialLook::BASE_COLOR], "leaf.glb#Leaf.baseColor");
    });
    EXPECT_EQ(model->findMaterial("Laef").error(), R"(there is no material "Laef", did you mean "Leaf"? There are: Leaf, Stem)");
    const auto same = Assets::i().material("leaf.glb#Leaf");
    EXPECT_TRUE(same.ready());
    EXPECT_EQ(same.get(), &model->material(number));

    const auto missing = Assets::i().model("nothing.glb");
    EXPECT_EQ(toBytes(seen([&]() -> const Material& { return missing->material(cook::NONE); }).color), MAGENTA);
}

// materials/top.lua says something, the one below it something else, and the rest comes from a model.
TEST_F(AssetsTest, AMaterialTakesTheRestFromAnotherOne) {
    writeModel("leaf.glb", leaf(RED));
    writePicture("green.png", GREEN);
    files_.write("materials/middle.lua", R"(return {
        from = "leaf.glb#Leaf",
        base_color = "green.png",
        roughness = 0.1,
        emission = { "#FF0000", 4 },
    })");
    files_.write("materials/top.lua", R"(return { from = "materials/middle", roughness = 0.2, alpha = "blend", tint = "#80FF80" })");
    files_.write("materials/bare.lua", R"(return { from = "materials/top", base_color = false, emission = { 0, 0, 1 }, both_sides = false })");
    files_.write("materials/plain.lua", R"(return { from = "mle/materials/standard" })");
    files_.write("materials/empty.lua", "return {}");
    tell();
    waitForJobs();
    const Log log;
    const auto top = Assets::i().material("materials/top");
    const auto bare = Assets::i().material("materials/bare", {.urgent = true});
    const auto plain = Assets::i().material("materials/plain");
    const auto empty = Assets::i().material("materials/empty");
    EXPECT_EQ(top.state(), AssetState::LOADING);
    settle();
    EXPECT_EQ(withoutDebug(log.text()), "");
    ASSERT_TRUE(top.ready() && bare.ready() && plain.ready() && empty.ready());
    const auto look = seen(top);
    EXPECT_LT(glm::distance(look.color, vec4f(0, 1, 0, 1)), 0.001F);
    EXPECT_EQ(look.emission, vec3f(4, 0, 0));
    EXPECT_EQ(look.roughness, 0.2F);
    EXPECT_EQ(look.metallic, 0.75F);
    EXPECT_EQ(look.cutoff, 0.0F) << "Only a mask cuts.";
    EXPECT_EQ(look.flags, MATERIAL_PREMULTIPLIED) << "The cooker does this with every picture that is a file.";
    EXPECT_EQ(top->look().alpha, MaterialLook::Alpha::BLEND);
    EXPECT_TRUE(top->look().both_sides);

    EXPECT_LT(glm::distance(vec3f{seen(bare).color}, linear(vec3f{0x80, 0xFF, 0x80} / 255.0F)), 0.001F) << "No picture, but the tint";
    EXPECT_EQ(seen(bare).emission, vec3f(0, 0, 1));
    EXPECT_FALSE(bare->look().both_sides);

    const auto one = seen(plain);
    const auto other = seen(empty);
    EXPECT_TRUE(std::ranges::equal(std::as_bytes(std::span{&one, 1}), std::as_bytes(std::span{&other, 1})))
        << "The file of the engine says what counts without it.";
    EXPECT_EQ(one.color, vec4f(1));
}

TEST_F(AssetsTest, ASurfaceHasItsOwnParameters) {
    for (const auto& [name, color] : {std::pair{"green.png", GREEN}, {"blue.png", BLUE}}) {
        writePicture(name, color);
    }
    files_.write("surfaces/wisp.glsl", "");
    files_.write("surfaces/wisp.lua", WISP);
    files_.write("surfaces/other.lua", R"(return { shader = "surfaces/wisp.glsl", parameters = { where = { type = "vec3", default = { 1, 2, 3 } } } })");
    files_.write("materials/wisp.lua", R"(return { surface = "surfaces/wisp", glow = 3, a_mask = "green.png", tint = "#FF0000" })");
    files_.write("materials/plain.lua", R"(return { surface = "surfaces/wisp" })");
    files_.write("materials/child.lua", R"(return { from = "materials/wisp", inner = "#0000FF" })");
    files_.write("materials/other.lua", R"(return { from = "materials/wisp", surface = "surfaces/other" })");
    files_.write("materials/again.lua", R"(return { from = "materials/wisp", surface = "surfaces/wisp" })");
    tell();
    waitForJobs();
    const Log log;
    std::vector<MaterialHnd> materials;
    for (const auto* const name : {"wisp", "plain", "child", "other", "again"}) {
        materials.push_back(Assets::i().material(fmt::format("materials/{}", name)));
    }
    settle();
    EXPECT_EQ(withoutDebug(log.text()), "");
    const auto& surface = *materials[0]->look().surface;
    EXPECT_EQ(surface.name, "surfaces/wisp");
    EXPECT_EQ(surface.shader, "surfaces/wisp.glsl");
    std::vector<std::string> names;
    std::ranges::transform(surface.parameters, std::back_inserter(names), [](const auto& p) { return fmt::format("{} {}", p.name, p.first); });
    EXPECT_EQ(names, (std::vector<std::string>{"a_mask 0", "glow 1", "inner 2", "noise 6"})) << "Whoever makes the shader needs the same order.";

    EXPECT_EQ(toBytes(seen(materials[0]).picture), GREEN);
    EXPECT_EQ(seen(materials[0]).values, vec4f(3, 1, 0, 0));
    EXPECT_EQ(toBytes(seen(materials[1]).picture), BLUE) << "The default";
    EXPECT_EQ(seen(materials[1]).values, vec4f(2, 1, 0, 0));
    EXPECT_EQ(toBytes(seen(materials[2]).picture), GREEN);
    EXPECT_EQ(seen(materials[2]).values, vec4f(3, 0, 0, 1));
    EXPECT_EQ(seen(materials[2]).color, vec4f(1, 0, 0, 1));
    const auto data = as<const Material&>(*materials[0]).data();
    EXPECT_EQ(data.surface[6], NO_PICTURE);
    const auto other = materials[3]->data();
    EXPECT_EQ(std::bit_cast<vec3f>(std::array{other.surface[0], other.surface[1], other.surface[2]}), vec3f(1, 2, 3)) << "Nothing of the other surface";
    EXPECT_EQ(other.base_color, vec4f(1, 0, 0, 1));
    EXPECT_EQ(seen(materials[4]).values, vec4f(3, 1, 0, 0)) << "The same surface once more changes nothing.";
    EXPECT_EQ(toBytes(seen(materials[4]).picture), GREEN);
}

TEST_F(AssetsTest, EveryPictureHasItsPlace) {
    std::vector<TextureHnd> pictures;
    for (int i = 0; i < 4; ++i) {
        const auto name = fmt::format("{}.png", i);
        writePicture(name, {16, 16}, [&](vec2u) { return vec4u8{i, 0, 0, 255}; }, R"(use = "data")");
        tell();
        pictures.push_back(Assets::i().texture(name));
    }
    files_.write("materials/all.lua", R"(return { base_color = "0.png", emission_map = "1.png", normal = "2.png", orm = "3.png" })");
    tell();
    const auto material = Assets::i().material("materials/all");
    settle();
    ASSERT_TRUE(material.ready());
    const auto data = material->data();
    EXPECT_EQ((std::array{data.base_color_tex, data.emission_tex, data.normal_tex, data.orm_tex}),
              (std::array{pictures[0]->tex(), pictures[1]->tex(), pictures[2]->tex(), pictures[3]->tex()}));
}

// With the message alone everybody has to find the mistake.
TEST_F(AssetsTest, MistakesInMaterialsHaveTheirPlace) {
    writeModel("leaf.glb", leaf(RED));
    writePicture("green.png", GREEN);
    files_.write("surfaces/wisp.glsl", "");
    files_.write("surfaces/wisp.lua", R"(return { shader = "surfaces/wisp.glsl", parameters = { glow = { type = "number" } } })");
    files_.write("surfaces/greedy.lua", R"(return {
        shader = "surfaces/wisp.glsl",
        parameters = { a = { type = "vec4" }, b = { type = "vec4" }, c = { type = "vec4" }, d = { type = "number" } } })");
    files_.write("surfaces/thief.lua", R"(return { shader = "surfaces/wisp.glsl", parameters = { tint = { type = "color" } } })");
    struct Case {
        std::string name;
        std::string code;
        std::string message;
        bool works = false;
    };
    const std::vector<Case> cases{
        {"syntax", "return { tint = }", "mods/bob/materials/syntax.lua:1: unexpected symbol"},
        {"nothing", "local x = 3", "neither returns something"},
        {"number", "return 3", "mods/bob/materials/number.lua: expected a table, got 3"},
        {"typo", "return {\n rougness = 0.5 }", R"(materials/typo.lua:2: rougness: nothing reads this key, did you mean "roughness"?)", true},
        {"range", "return {\n roughness = 1.5 }", "materials/range.lua:2: roughness: expected a number from 0 to 1, got 1.5", true},
        {"light", "return { emission = { \"red\", -1 } }", "emission: expected { color, strength }: the strength is at least 0", true},
        {"picture", "return { base_color = \"gren.png\" }", R"(base_color: there is no file "gren.png", did you mean "green.png"?)", true},
        {"model", "return { from = \"leaf.glb#Laef\" }",
         R"(materials/model.lua:1: from: mods/bob/leaf.glb: there is no material "Laef", did you mean "Leaf"?)"},
        {"parent", "return { from = \"materials/modle\" }", R"(from: there is no file "materials/modle.lua", did you mean "materials/model.lua"?)"},
        {"circle", "return { from = \"materials/circle2\" }", "a material comes from itself: materials/circle -> materials/circle2 -> materials/circle"},
        {"surface", "return { surface = \"surfaces/wsip\", glow = 1 }", R"(did you mean "surfaces/wisp.lua"?)"},
        {"parameter", "return { surface = \"surfaces/wisp\",\n glwo = 1 }", R"(materials/parameter.lua:2: glwo: nothing reads this key, did you mean "glow"?)",
         true},
        {"greedy", "return { surface = \"surfaces/greedy\" }", "there is place for 12 numbers, and these are more"},
        {"thief", "return { surface = \"surfaces/thief\" }", R"(every material has "tint" already, so this parameter needs another name)"},
        {"normal", "return { normal = \"green.png\" }", R"(materials/normal: green.png was cooked as a picture with colors)", true},
    };
    for (const auto& one : cases) {
        files_.write(fmt::format("materials/{}.lua", one.name), one.code);
    }
    files_.write("materials/circle2.lua", "return { from = \"materials/circle\" }");
    tell();
    waitForJobs();
    for (const auto& one : cases) {
        const Log log;
        const auto material = Assets::i().material("materials/" + one.name);
        settle();
        const auto text = withoutDebug(log.text());
        EXPECT_EQ(material.ready(), one.works) << one.name;
        EXPECT_EQ(count(text, one.message), 1U) << one.name << ":\n" << text;
        EXPECT_EQ(count(text, "\n"), 1U) << one.name << ":\n" << text;
        EXPECT_EQ(colorOf(material), one.works ? vec4u8{255} : MAGENTA) << one.name;
    }
    const Log log;
    const auto wrong = Assets::i().material("materials/nothng");
    EXPECT_EQ(wrong.state(), AssetState::LOADING);
    settle();
    EXPECT_EQ(count(log.text(), R"(there is no file "materials/nothng.lua", did you mean "materials/nothing.lua"?)"), 1U) << log.text();
}

// A boss that looks different, for everybody who has this material
TEST_F(AssetsTest, AMaterialCanTakeThePlaceOfAnotherOne) {
    writeModel("leaf.glb", leaf(RED));
    writePicture("green.png", GREEN);
    files_.write("materials/autumn.lua", R"(return { from = "leaf.glb#Leaf", base_color = "green.png", tint = "white" })");
    tell();
    auto& assets = Assets::i();
    const auto model = assets.model("leaf.glb");
    settle();
    const auto color = [&] { return toBytes(seen([&]() -> const Material& { return model->material(model->findMaterial("Leaf").value()); }).color); };
    EXPECT_TRUE(isLike(color(), RED));
    assets.replaceMaterial("leaf.glb#Leaf", "materials/autumn");
    settle();
    EXPECT_TRUE(isLike(color(), GREEN));
    assets.replaceMaterial("leaf.glb#Leaf", "");
    settle();
    EXPECT_TRUE(isLike(color(), RED));
}

// The card is still busy with a frame when the material changes for the next one.
TEST_F(AssetsTest, EveryFrameHasTheMaterialsOfItsTime) {
    files_.write("materials/a.lua", R"(return { tint = "#FF0000" })");
    tell();
    const auto material = Assets::i().material("materials/a");
    settle();
    const auto pipeline = Pipelines::i().add<MaterialPC>(ComputeCI{.name = "Material", .shader = "shaders/material.comp"});
    std::ignore = pipeline.waitReady();
    for (int i = 0; i < 10; ++i) {
        const auto before = i % 2 == 0 ? RED : GREEN;
        const auto after = i % 2 == 0 ? GREEN : RED;
        const auto results = unwrap(Gpu::i().create(BufferCI{.name = "Seen", .size = 2 * sizeof(SeenMaterial)}));
        const auto look = [&](u64 which) {
            return [&, which](GpuFrame& gpu_frame) {
                Assets::i().beginDrawing();
                Commands cmd{gpu_frame.cmd()};
                cmd.bind(
                    pipeline,
                    {.materials = Assets::i().materials(), .seen = results->address() + (which * sizeof(SeenMaterial)), .index = material->index(), .pad = 0});
                cmd.dispatch({1, 1, 1});
            };
        };
        files_.write("materials/a.lua", fmt::format(R"(return {{ tint = "{}" }})", after == RED ? "#FF0000" : "#00FF00"));
        tell();
        waitForJobs();
        {
            Brake brake;
            const auto stop = brake.wait();
            const auto* const old = material.get();
            // Its new version is only shown in the second frame.
            std::vector<Assets::Arriving> later;
            std::swap(later, Assets::i().arriving_);
            runFrame(look(0), {&stop, 1});
            std::swap(later, Assets::i().arriving_);
            runFrame(look(1));
            EXPECT_NE(material.get(), old);
            brake.release();
        }
        onMain([] { Assets::i().beginFrame(); });
        const auto colors = readValues<SeenMaterial>(*results);
        EXPECT_EQ(toBytes(colors[0].color), before);
        EXPECT_EQ(toBytes(colors[1].color), after);
    }
}

TEST_F(AssetsTest, MaterialsAreInLuaDataAndInGroups) {
    writeModel("leaf.glb", leaf(RED));
    files_.write("materials/a.lua", "return {}");
    writePicture("orc.png", RED);
    tell();
    onMain([] {
        Lua lua;
        lua.init();
        const auto read = [&](const std::string& code) { return lua::to<MaterialHnd>(unwrap(lua.run(code))); };
        EXPECT_EQ(read(R"("materials/a")").value(), Assets::i().material("materials/a"));
        EXPECT_EQ(read(R"("leaf.glb#Stem")").value(), Assets::i().material("leaf.glb#Stem"));
        EXPECT_EQ(read(R"("leaf.glb#Stme")").error(), R"(mods/bob/leaf.glb: there is no material "Stme", did you mean "Stem"? There are: Leaf, Stem)");
        EXPECT_EQ(read(R"("materials/b")").error(), R"(there is no file "materials/b.lua", did you mean "materials/a.lua"?)");
        EXPECT_EQ(read(R"("orc.png")").error(), "mods/bob/orc.png: there is no material in this file");
        EXPECT_EQ(read("3").error(), "expected the name of a file, got 3");
    });
    const std::vector<std::string> names{"materials/a", "leaf.glb#Leaf", "materials/b", "leaf.glb#Stme"};
    const auto group = Assets::i().group(names);
    settle();
    EXPECT_EQ(group.progress(), 1.0F);
    EXPECT_EQ(group.failed(), (std::vector<std::string>{"materials/b", "leaf.glb#Stme"}));
    EXPECT_TRUE(Assets::i().material("leaf.glb#Leaf").ready());
}

// Rows of old materials are used again, and a new one never looks like the old one.
TEST_F(AssetsTest, ManyMaterialsComeAndGo) {
    constexpr int COUNT = 40;
    for (int i = 0; i < COUNT; ++i) {
        files_.write(fmt::format("materials/{}.lua", i), fmt::format("return {{ metallic = {}, roughness = 0.5 }}", as<f32>(i) / COUNT));
    }
    tell();
    writePicture("large.png", RED, {600, 600});
    tell();
    auto& assets = Assets::i();
    ASSERT_EQ(assets.memory_setting_.set(1), Result::OK);
    for (int round = 0; round < 5; ++round) {
        std::vector<std::pair<int, MaterialHnd>> materials;
        for (int i = round; i < COUNT; i += 1 + round) {
            materials.emplace_back(i, assets.material(fmt::format("materials/{}", i)));
        }
        const auto large = assets.texture("large.png");  // More than there is memory for, so whatever is unused goes.
        settle();
        for (const auto& [i, material] : materials) {
            ASSERT_EQ(material->data().metallic, as<f32>(i) / COUNT);
            ASSERT_EQ(seen(material).metallic, as<f32>(i) / COUNT);
        }
    }
    EXPECT_LE(assets.material_data_.size(), as<usize>(COUNT + Material::FIRST_FREE));
    assets.material_data_.resize(Assets::MAX_MATERIALS);
    assets.free_rows_.clear();
    const Log log;
    files_.write("materials/more.lua", "return {}");
    tell();
    const auto more = assets.material("materials/more");
    settle();
    EXPECT_EQ(more.state(), AssetState::FAILED);
    EXPECT_TRUE(log.text().contains("materials/more: there cannot be more than 16381 materials")) << log.text();
}
