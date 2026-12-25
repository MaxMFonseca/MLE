#include <algorithm>
#include <cmath>

#include "AssetsTest.h"

namespace {
using cook::ClipInfo;
using cook::MeshInfo;
using cook::SkeletonInfo;
using cook::TextureInfo;
using cook::Transform;

/// An orc with an event, and a place in its hand
Sources orcWithSettings() {
    Sources ret{.files = {{"orc.glb", orc().bytes()}}};
    ret.write("orc.glb.lua", R"(return {
        clips = { Bow = { loop = false, events = { { 0.4, "sorry" } } } },
        sockets = { hand = { joint = "Spine", position = { 0, 1, 0 } } },
    })");
    return ret;
}

/// Three rows of a matrix for each joint
mat4f toMatrix(const std::array<vec4f, 3>& rows) {
    return glm::transpose(mat4f{rows[0], rows[1], rows[2], vec4f{0, 0, 0, 1}});
}

/// Where the vertices are in this pose, calculated with what the processor has
std::vector<vec3f> placesOf(const Model& model, const Cooked& cooked, std::span<const Transform> pose) {
    std::vector<mat4f> joints;
    for (usize i = 0; i < pose.size(); ++i) {
        const u32 parent = model.skeleton()->joints[i].parent;
        joints.push_back((parent == cook::NONE ? mat4f{1.0F} : joints[parent]) * pose[i].matrix());
    }
    const auto data = cooked.data<MeshInfo>();
    std::vector<vec3f> ret;
    for (usize i = 0; i < data.positions.size(); ++i) {
        vec4f place{0.0F};
        for (glm::length_t k = 0; k < 4; ++k) {
            const auto joint = data.skin[i].joints[k];
            place += joints[joint] * toMatrix(model.inverseBind()[joint]) * vec4f{data.positions[i], 1} * (as<f32>(data.skin[i].weights[k]) / 255.0F);
        }
        ret.emplace_back(place);
    }
    return ret;
}
}  // namespace

// Rules of a game need them in the moment in which something happens: how long is the attack, and when does it hit?
TEST_F(AssetsTest, FactsAreThereAtOnce) {
    const auto cooked = write("orc.glb", orcWithSettings());
    tell();
    const auto model = Assets::i().model("orc.glb#Orc");
    const auto clip = Assets::i().clip("orc.glb#Bow");
    EXPECT_EQ(model.state(), AssetState::LOADING);
    EXPECT_EQ(clip.state(), AssetState::LOADING);
    EXPECT_EQ(model->bounds().max(), cooked.info<MeshInfo>().box.max());
    ASSERT_NE(model->skeleton(), nullptr);
    EXPECT_EQ(model->skeleton()->joints.back().name, "Spine");
    ASSERT_NE(model->socket("hand"), nullptr);
    EXPECT_EQ(model->skeleton()->joints[model->socket("hand")->joint].name, "Spine");
    EXPECT_EQ(model->socket("foot"), nullptr);
    EXPECT_EQ(clip->duration(), 1.0F);
    EXPECT_FALSE(clip->loops());
    ASSERT_EQ(clip->events().size(), 1U);
    EXPECT_EQ(clip->events()[0].name, "sorry");
    EXPECT_EQ(clip->skeleton().joints_hash, model->skeleton()->joints_hash);
}

// Who draws and moves things needs no if for something that is still loading, or for a handle that nobody has filled.
TEST_F(AssetsTest, StandInsWorkLikeTheRealThing) {
    const auto cooked = write("orc.glb", orcWithSettings());
    tell();
    const NoWorkers nobody;
    const auto model = Assets::i().model("orc.glb#Orc");
    const auto clip = Assets::i().clip("orc.glb#Bow");
    frame([&](GpuFrame&) {
        for (const auto* const shown : {model.get(), ModelHnd{}.get()}) {
            const auto& box = shown->geometry();
            EXPECT_EQ(box.skin, 0U) << "Nothing moves it.";
            ASSERT_EQ(box.mesh->submeshes.size(), 1U);
            // The corners of the box are those of the model.
            const auto& on_card = *Assets::i().box_;
            EXPECT_EQ(box.positions, on_card.place.address());
            const auto bytes = unwrap(readback(on_card.place.buffer(), on_card.place.offset, on_card.bytes));
            auto bounds = AABB::empty();
            for (const vec3f p : box.mesh->data(bytes).positions) {
                bounds.expand(vec3f{box.to_model * vec4f{p, 1.0F}});
            }
            EXPECT_LT(glm::distance(bounds.min(), shown->bounds().min()), 1e-5F);
            EXPECT_LT(glm::distance(bounds.max(), shown->bounds().max()), 1e-5F);
        }
        EXPECT_NE(TextureHnd{}->tex(), 0U);
        EXPECT_EQ(ClipHnd{}->duration(), 1.0F);
    });
    // The pose of rest, and nothing behind it.
    std::vector<Transform> pose(5, {.position = vec3f{9}});
    Assets::i().clip("orc.glb#Bow")->sample(0.3F, pose);
    const auto& joints = cooked.info<SkeletonInfo>().joints;
    ASSERT_EQ(joints.size(), 3U);
    EXPECT_EQ(pose[2].position, joints[2].rest.position);
    EXPECT_EQ(pose[2].rotation, joints[2].rest.rotation);
    EXPECT_EQ(pose[4].position, vec3f{0});
    EXPECT_EQ(clip->tracks(), 0U);
}

// One frame sees one state, on both threads.
TEST_F(AssetsTest, ChangesOnlyBetweenTwoFrames) {
    writePicture("red.png", RED);
    tell();
    TextureHnd red;
    {
        const NoWorkers nobody;
        red = Assets::i().texture("red.png");
        EXPECT_EQ(colorOf(red), GREY);
    }
    waitForJobs();
    EXPECT_FALSE(red.ready());
    runFrame([&](GpuFrame&) {
        EXPECT_FALSE(red.ready()) << "It has arrived, but nobody has said so.";
        Assets::i().beginDrawing();
        EXPECT_TRUE(red.ready());
        onMain([&] {
            EXPECT_FALSE(red.ready()) << "This update has begun before.";
            Assets::i().beginFrame();
            EXPECT_TRUE(red.ready());
            EXPECT_EQ(red->size(), vec2u(16));
        });
    });
    EXPECT_EQ(colorOf(red), RED);
}

// While it loads and frames go on, each of them shows the stand-in or all of it.
TEST_F(AssetsTest, NobodySeesHalfOfAPicture) {
    constexpr u32 SIZE = 1024;  // As large as the ring for uploads
    writePicture("large.png", {SIZE, SIZE}, [](vec2u) { return RED; });
    tell();
    for (int i = 0; i < 5; ++i) {
        const auto large = Assets::i().texture("large.png");
        bool was_ready = false;
        while (!was_ready) {
            was_ready = large.ready();
            EXPECT_EQ(colorOf(large), large.ready() ? RED : GREY);
        }
        assets_.reset();
        assets_.emplace();
    }
}

// Everything that a vertex shader reads, through the addresses that the scene uses too.
TEST_F(AssetsTest, AShaderPutsTheVerticesWhereTheClipWantsThem) {
    const auto cooked = write("orc.glb", orcWithSettings());
    tell();
    const auto model = Assets::i().model("orc.glb");
    const auto clip = Assets::i().clip("orc.glb");
    settle();
    ASSERT_TRUE(model.ready() && clip.ready());
    const auto& info = model->info();
    const auto pipeline = Pipelines::i().add<ModelPC>(ComputeCI{.name = "Model", .shader = "shaders/model.comp"});
    for (const u32 clip_frame : {0U, 1U, clip->info().frames / 3, clip->info().frames - 1}) {
        const bool has_clip = clip_frame > 0;  // Otherwise it is the pose of rest.
        const auto results = unwrap(Gpu::i().create(BufferCI{.name = "Results", .size = u64{info.vertices} * 3 * sizeof(vec4f)}));
        frame([&](GpuFrame& gpu_frame) {
            const auto& geometry = model->geometry();
            Commands cmd{gpu_frame.cmd()};
            cmd.bind(pipeline, {
                                   .positions = geometry.positions,
                                   .attributes = geometry.attributes,
                                   .skin = geometry.skin,
                                   .joints = geometry.joints,
                                   .tracks = clip->tracks(),
                                   .samples = clip->samples(),
                                   .results = results->address(),
                                   .vertices = info.vertices,
                                   .has_clip = has_clip ? 1U : 0U,
                                   .frame = clip_frame,
                                   .columns = clip->info().columns,
                               });
            cmd.dispatchPixels({info.vertices, 1});
        });
        std::vector<Transform> pose;
        std::ranges::transform(model->skeleton()->joints, std::back_inserter(pose), &SkeletonInfo::Joint::rest);
        if (has_clip) {
            clip->sample(clip->duration() * as<f32>(clip_frame) / as<f32>(clip->info().frames - 1), pose);
        }
        const auto expected = placesOf(*model, cooked, pose);
        const auto seen = readValues<vec4f>(*results);
        const auto attributes = cooked.data<MeshInfo>().attributes;
        f32 error = 0.0F;
        for (usize i = 0; i < expected.size(); ++i) {
            const auto& look = attributes[i];
            error = std::max({error, glm::distance(vec3f{seen[i * 3]}, expected[i]), std::abs(seen[i * 3].w - look.uv.x),
                              glm::distance(vec3f{seen[(i * 3) + 1]}, cook::unpackDirection(look.normal)),
                              glm::distance(vec3f{seen[(i * 3) + 2]}, cook::unpackDirection(look.tangent))});
            ASSERT_EQ(seen[(i * 3) + 2].w, look.tangent.y % 2 != 0 ? -1.0F : 1.0F);
        }
        EXPECT_LT(error, 1e-4F) << "Frame " << clip_frame;
    }

    const auto bytes = unwrap(readback(Assets::i().box_->place.buffer()));  // Everything is in this one.
    const std::span indices{rAs<const u16*>(bytes.data()), bytes.size() / sizeof(u16)};
    EXPECT_TRUE(std::ranges::equal(indices.subspan(model->geometry().first_index, info.indices), cooked.data<MeshInfo>().indices));
}

// All mips, with and without gaps between them in the file, and compressed ones too: what a shader reads is what the artist has painted.
TEST_F(AssetsTest, PicturesLookLikeTheirSource) {
    const auto pixel = [](vec2u at) { return vec4u8{at.x * 8, at.y * 8, 128, 255}; };
    const vec2u size{29, 13};
    for (const std::string settings : {R"(format = "rgba8")", "", R"(use = "mask")", R"(use = "normal")", R"(use = "data")"}) {
        const auto cooked = writePicture("ramp.png", size, pixel, settings);
        tell();
        assets_.reset();
        assets_.emplace();
        const auto texture = Assets::i().texture("ramp.png");
        settle();
        ASSERT_TRUE(texture.ready());
        const auto& image = texture->image();
        const auto& info = cooked.info<TextureInfo>();
        ASSERT_EQ(image.mips(), 5U);
        const auto data = cooked.file.data(*cooked.part<TextureInfo>());
        for (u32 mip = 0; mip < image.mips(); ++mip) {
            EXPECT_TRUE(same(unwrap(readback(image, mip)), data.subspan(info.offset(mip), info.bytes(mip)))) << settings << " mip " << mip;
        }
        if (settings.contains("mask") || settings.contains("normal")) {
            continue;  // They have other channels.
        }
        std::vector<Probe> probes(usize{size.x} * size.y);
        for (u32 i = 0; i < probes.size(); ++i) {
            probes[i] = {.image = texture->tex(), .how = READ_PIXEL, .smp = 0, .mip = 0, .at = {i % size.x, i / size.x, 0, 0}};
        }
        const auto seen = probe(probes);
        const auto linear = [&](u8 v) { return settings.contains("data") ? as<f32>(v) / 255.0F : std::pow(((as<f32>(v) / 255.0F) + 0.055F) / 1.055F, 2.4F); };
        f32 error = 0.0F;
        for (u32 i = 0; i < seen.size(); ++i) {
            const auto expected = pixel({i % size.x, i / size.x});
            error = std::max({error, std::abs(seen[i].r - linear(expected.r)), std::abs(seen[i].g - linear(expected.g))});
        }
        EXPECT_LT(error, settings.contains("rgba8") ? 0.005F : 0.05F) << settings;
    }
}

TEST_F(AssetsTest, TheSameNameIsTheSameAssetAndTheSameContentIsOnTheCardOnce) {
    const auto orc_file = writeModel("a.glb", orc());
    writeModel("b.glb", orc());
    const auto red = writePicture("c.png", RED);
    writePicture("d.png", RED);
    writePicture("e.png", GREEN);
    tell();
    auto& assets = Assets::i();
    const auto a = assets.model("a.glb#Orc");
    EXPECT_EQ(a, assets.model("a.glb#Orc"));
    settle();
    const u64 one = assets.memory().used;
    const auto b = assets.model("b.glb#Orc");
    settle();
    EXPECT_NE(a, b);
    EXPECT_TRUE(b.ready());
    EXPECT_EQ(assets.memory().used, one);
    EXPECT_EQ(a->geometry().positions, b->geometry().positions);

    // Nobody reads it from the disk for that, so nobody finds out that the data is damaged there.
    auto damaged = orc_file.bytes;
    damaged[as<usize>(orc_file.part<MeshInfo>()->offset)] ^= 1U;
    write("damaged.glb", damaged);
    tell();
    const auto known = assets.model("damaged.glb");
    settle();
    EXPECT_TRUE(known.ready());

    const std::vector pictures{assets.texture("c.png"), assets.texture("d.png"), assets.texture("e.png")};
    settle();
    EXPECT_EQ(pictures[0]->tex(), pictures[1]->tex());
    EXPECT_NE(pictures[0]->tex(), pictures[2]->tex());
    EXPECT_EQ(assets.memory().used, one + (2 * red.part<TextureInfo>()->size));
}

// A model whose picture is a file of its own
TEST_F(AssetsTest, SharedPicturesAreFoundToo) {
    std::vector<std::pair<std::string, Bytes>> shared;
    const Sources sources{.files = {{"orc.glb", orc().bytes()}}};
    const Cooked cooked{cook::cook("orc.glb", sources.read(), {}, cook::Quality::FAST, [&](const cook::Part& part, std::span<const u8> data) {
        shared.emplace_back(part.sharedName(), Bytes{data.begin(), data.end()});
    })};
    write("orc.glb", cooked.bytes);
    for (const auto& [name, data] : shared) {
        write(name, data);
    }
    tell();
    {
        const auto skin = Assets::i().texture("orc.glb#baseColor");
        settle();
        ASSERT_TRUE(skin.ready());
        EXPECT_EQ(skin->size(), vec2u(100, 80));
    }

    // It is gone, or damaged.
    for (const bool is_gone : {true, false}) {
        assets_.reset();
        assets_.emplace();
        for (auto& [name, data] : shared) {
            if (is_gone) {
                files_.remove(name + ".cooked");
            } else {
                data[100] ^= 1U;
                write(name, data);
            }
        }
        tell();
        const Log log;
        const auto lost = Assets::i().texture("orc.glb#baseColor");
        settle();
        EXPECT_EQ(lost.state(), AssetState::FAILED);
        EXPECT_TRUE(log.text().contains(is_gone ? "needs shared/" : "is damaged")) << log.text();
    }
}

// The message has to be enough to repair the name, and a thousand goblins with the same mistake make one line.
TEST_F(AssetsTest, WrongNamesFailAtOnceAndAreReportedOnce) {
    writeModel("orc.glb", orc());
    files_.write("raw.png", "This is no picture.");
    files_.write("old.glb.cooked", "Neither is this a model.");
    tell();
    const Log log;
    const auto expect = [&](const auto& handle, std::string_view message) {
        EXPECT_EQ(handle.state(), AssetState::FAILED);
        EXPECT_EQ(count(log.text(), message), 1U) << message << "\n" << log.text();
    };
    for (int i = 0; i < 3; ++i) {
        const auto no_file = Assets::i().model("ork.glb");
        expect(no_file, R"(there is no file "ork.glb", did you mean "orc.glb"?)");
        EXPECT_EQ(no_file->bounds().size(), vec3f(1));
        expect(Assets::i().model("orc.glb#Ork"), R"(orc.glb: there is no mesh "Ork", did you mean "Orc"? There are: Orc)");
        expect(Assets::i().clip("orc.glb#Orc"), R"(orc.glb: there is no clip "Orc")");
        expect(Assets::i().model("old.glb"), "old.glb.cooked: this is no cooked file");
        const auto raw = Assets::i().texture("raw.png");
        settle();
        expect(raw, "mods/bob/raw.png");
        EXPECT_EQ(colorOf(raw), MAGENTA);
        // Its memory may be needed for something else.
        ASSERT_EQ(Assets::i().memory_setting_.set(1), Result::OK);
        frame();
    }
}

// The front of a file can be right although the rest is not. Then the facts still count.
TEST_F(AssetsTest, DamagedDataFailsAndIsNeverShown) {
    auto cooked = writeModel("orc.glb", orc());
    const auto damage = [&](const cook::Part& part) {
        auto bytes = cooked.bytes;
        bytes[as<usize>(part.offset + (part.size / 2))] ^= 1U;
        write("orc.glb", bytes);
        tell();
        assets_.reset();
        assets_.emplace();
    };
    for (const auto* const part : {cooked.part<MeshInfo>(), cooked.part<SkeletonInfo>()}) {
        damage(*part);
        const Log log;
        const auto model = Assets::i().model("orc.glb");
        const auto clip = Assets::i().clip("orc.glb");
        settle();
        EXPECT_EQ(model.state(), AssetState::FAILED);
        EXPECT_EQ(model->bounds().max(), cooked.info<MeshInfo>().box.max());
        EXPECT_EQ(model->geometry().mesh->vertices, 24U) << "A box";
        EXPECT_TRUE(clip.ready()) << "This part is fine.";
        EXPECT_EQ(count(log.text(), "orc.glb.cooked is damaged"), 1U) << log.text();
        EXPECT_EQ(Assets::i().on_card_.size(), 1U) << "Only the clip";
    }
    // Only the first half of it is there.
    cooked.bytes.resize(cooked.bytes.size() / 2);
    write("orc.glb", cooked.bytes);
    tell();
    assets_.reset();
    assets_.emplace();
    const auto model = Assets::i().model("orc.glb");
    settle();
    EXPECT_EQ(model.state(), AssetState::FAILED);
}

// The cooker writes a file again between a look at its facts and the moment in which a job reads its data.
TEST_F(AssetsTest, AFileThatChangesWhileItLoadsIsReadAgain) {
    writeModel("orc.glb", orc(10));
    tell();
    std::optional<NoWorkers> nobody{std::in_place};
    const auto model = Assets::i().model("orc.glb#Orc");
    const auto* const before = model.get();
    const u32 vertices = before->info().vertices;
    const auto second = writeModel("orc.glb", orc(12));
    tell();
    nobody.reset();
    settle();
    ASSERT_TRUE(model.ready());
    EXPECT_EQ(model->info().vertices, second.info<MeshInfo>().vertices);
    EXPECT_NE(model->info().vertices, vertices);
    EXPECT_EQ(before->info().vertices, vertices) << "Somebody may still work with it.";
    EXPECT_EQ(before->socket("hand"), nullptr);
}

// Somebody who scrolls through a thousand icons only wants those that he sees in the end.
TEST_F(AssetsTest, WhatNobodyWantsAnyMoreIsNotLoaded) {
    for (int i = 0; i < 20; ++i) {
        writePicture(fmt::format("{}.png", i), {i, 0, 0, 255});
    }
    tell();
    TextureHnd last;
    {
        const NoWorkers nobody;
        for (int i = 0; i < 20; ++i) {
            last = Assets::i().texture(fmt::format("{}.png", i));
        }
    }
    settle();
    EXPECT_TRUE(last.ready());
    EXPECT_EQ(Assets::i().on_card_.size(), 1U);
    const auto again = Assets::i().texture("3.png");
    settle();
    EXPECT_TRUE(again.ready()) << "It is wanted again.";
}

TEST_F(AssetsTest, UrgentOnesComeFirst) {
    for (int i = 0; i < 30; ++i) {
        writePicture(fmt::format("{}.png", i), {i, 0, 0, 255});
    }
    tell();
    std::vector<TextureHnd> icons;
    std::vector<assets::Slot*> order;
    {
        const NoWorkers nobody;
        for (int i = 0; i < 30; ++i) {
            icons.push_back(Assets::i().texture(fmt::format("{}.png", i)));
        }
        icons.push_back(Assets::i().texture("29.png", {.urgent = true}));
        std::ranges::copy(Assets::i().queue_, std::back_inserter(order));
    }
    ASSERT_EQ(order.size(), 30U);
    EXPECT_EQ(order[0]->name, "29.png");
    EXPECT_EQ(order[1]->name, "0.png");
    settle();
    EXPECT_TRUE(std::ranges::all_of(icons, &TextureHnd::ready));
}

namespace {
struct Enemy {
    ModelHnd model;
    std::vector<ClipHnd> clips;
    TextureHnd icon;

    void read(lua::TableReader& r) {
        r.req("model", model);
        r.opt("clips", clips);
        r.opt("icon", icon);
    }
};
}  // namespace

TEST_F(AssetsTest, LuaDataHasNames) {
    writeModel("orc.glb", orc());
    writePicture("orc.png", RED);
    tell();
    onMain([] {
        Lua lua;
        lua.init();
        const auto read = [&](const std::string& code) { return lua::read<Enemy>(unwrap(lua.run(code)), "orc"); };
        const auto orc_r = read(R"({ model = "orc.glb#Orc", clips = { "orc.glb#Bow" }, icon = "orc.png" })");
        ASSERT_TRUE(orc_r.has_value());
        EXPECT_EQ(orc_r->model, Assets::i().model("orc.glb#Orc"));
        ASSERT_EQ(orc_r->clips.size(), 1U);
        EXPECT_EQ(orc_r->clips[0]->duration(), 1.0F);
        EXPECT_EQ(orc_r->icon.name(), "orc.png");

        const Log log;
        EXPECT_FALSE(read(R"({ model = "orc.glb#Ork" })").has_value());
        EXPECT_TRUE(log.text().contains(R"(orc.model: mods/bob/orc.glb: there is no mesh "Ork", did you mean "Orc"?)")) << log.text();
        EXPECT_TRUE(read(R"({ model = "orc.glb", icon = "ork.png" })").has_value());
        EXPECT_TRUE(log.text().contains(R"(orc.icon: there is no file "ork.png", did you mean "orc.png"?)")) << log.text();
        EXPECT_TRUE(read(R"({ model = "orc.glb", clips = { 3 } })").has_value());
        EXPECT_TRUE(log.text().contains("orc.clips[1]: expected the name of a file, got 3")) << log.text();
    });
}
