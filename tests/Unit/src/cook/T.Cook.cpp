#include <atomic>
#include <thread>

#include "Glb.h"

namespace {
using cook::MeshInfo;
using cook::Quality;
using cook::Rules;

Rules rules(std::string_view lines) {
    auto rules_r = Rules::parse("cook.lua", fmt::format("return {{ {} }}", lines));
    EXPECT_TRUE(rules_r.has_value()) << rules_r.error_or("");
    return std::move(rules_r).value_or(Rules{});
}
}  // namespace

/// So a build server and every other machine make the same files, and two files with the same part can be recognised.
TEST(Cook, TheSameInputGivesTheSameBytes) {
    Sources sources{.files = {{"orc.glb", orc().bytes()}}};
    sources.write("orc.glb.lua", "return { clips = { Bow = { loop = false } } }");
    const Cooked cooked{sources.cook("orc.glb")};
    EXPECT_EQ(cooked.file.parts().size(), 6U);
    EXPECT_EQ(cooked.info<MeshInfo>().errors.size(), 4U);
    std::atomic<int> same = 0;
    std::vector<std::thread> threads(8);
    std::ranges::generate(threads, [&] { return std::thread{[&] { same += sources.cook("orc.glb") == cooked.bytes ? 1 : 0; }}; });
    std::ranges::for_each(threads, &std::thread::join);
    EXPECT_EQ(same, 8);
}

/// A file knows everything it was made of, also what was not there.
TEST(Cook, KnowsWhenAFileIsOld) {
    auto glb = orc();
    Sources sources;
    sources.write("enemies/orc.gltf", glb.json("orc data.bin"));
    sources.files["enemies/orc data.bin"] = Bytes(glb.bin.begin(), glb.bin.end());
    sources.write("enemies/other.glb.lua", "return {}");
    const auto some_rules = rules(R"({ match = "enemies/*", max_texture = 64 }, { match = "ui/*", mips = false })");
    const Cooked cooked{sources.cook("enemies/orc.gltf", some_rules)};
    std::vector<std::string> names;
    std::ranges::transform(cooked.file.sources(), std::back_inserter(names), &cook::File::Source::name);
    EXPECT_EQ(names, (std::vector<std::string>{"enemies/orc.gltf", "enemies/orc.gltf.lua", "enemies/orc data.bin"}));

    const auto is_current = [&](const Sources& s, const Rules& r, Quality quality = Quality::FAST) {
        return cook::isCurrent(cooked.file, s.hash(), r, quality);
    };
    EXPECT_TRUE(is_current(sources, some_rules));
    EXPECT_TRUE(is_current(sources, rules(R"({ match = "enemies/*", max_texture = 64 }, { match = "ui/*", mips = true })"))) << "Not about this file";
    EXPECT_FALSE(is_current(sources, rules(R"({ match = "enemies/*", max_texture = 32 })")));
    EXPECT_FALSE(is_current(sources, some_rules, Quality::BEST));

    auto changed = sources;
    changed.files["enemies/orc data.bin"].back() ^= 1U;
    EXPECT_FALSE(is_current(changed, some_rules)) << "What the source needs";
    changed = sources;
    changed.files["enemies/orc.gltf"].push_back(' ');
    EXPECT_FALSE(is_current(changed, some_rules)) << "The source itself";
    changed = sources;
    changed.write("enemies/orc.gltf.lua", "return {}");
    EXPECT_FALSE(is_current(changed, some_rules)) << "Settings that were not there";
    changed = sources;
    changed.files.erase("enemies/orc data.bin");
    EXPECT_FALSE(is_current(changed, some_rules)) << "What is missing now";

    const Cooked best{sources.cook("enemies/orc.gltf", some_rules, Quality::BEST)};
    EXPECT_TRUE(cook::isCurrent(best.file, sources.hash(), some_rules, Quality::FAST)) << "Nobody needs a worse one.";
    EXPECT_FALSE(cook::isCurrent(cook::File{}, sources.hash(), some_rules, Quality::FAST));
}

/// The settings beside a file win over cook.lua, value by value.
TEST(Cook, SettingsOfAFileComeFirst) {
    Sources sources{.files = {{"orc.glb", orc().bytes()}}};
    sources.write("orc.glb.lua", "return { max_texture = 32 }");
    const Cooked cooked{sources.cook("orc.glb", rules(R"({ match = "*", max_texture = 16, mips = false, triangles = 500, lods = 1 })"))};
    const auto& texture = cooked.info<cook::TextureInfo>("baseColor");
    EXPECT_EQ(vec2u(texture.width, texture.mips), vec2u(32, 1));
    EXPECT_LE(cooked.info<MeshInfo>().triangles(), 500U);
    EXPECT_EQ(cooked.info<MeshInfo>().errors.size(), 1U);
}

TEST(Cook, FindsTheFilesOfAGltf) {
    const auto glb = orc();
    const Bytes bin(glb.bin.begin(), glb.bin.end());
    const auto parts_of = [](const Cooked& cooked) {
        std::vector<u64> ret;
        std::ranges::transform(cooked.file.parts(), std::back_inserter(ret), &cook::Part::hash);
        return ret;
    };
    const auto expected = parts_of(Cooked{glb});
    for (const auto& [uri, file] : std::vector<std::pair<std::string, std::string>>{{"orc.bin", "enemies/big/orc.bin"},
                                                                                    {"../a%20b/orc.bin", "enemies/a b/orc.bin"},
                                                                                    {"./x\\\\orc.bin", "enemies/big/x/orc.bin"},
                                                                                    {"../../orc.bin", "orc.bin"}}) {
        Sources sources{.files = {{file, bin}}};
        sources.write("enemies/big/orc.gltf", glb.json(uri));
        EXPECT_EQ(parts_of(Cooked{sources.cook("enemies/big/orc.gltf")}), expected) << uri;
    }
    const auto error = [&](std::string_view uri) {
        Sources sources;
        sources.write("enemies/orc.gltf", glb.json(uri));
        return sources.error("enemies/orc.gltf");
    };
    EXPECT_EQ(error("orc.bin"), "enemies/orc.gltf: there is no file \"enemies/orc.bin\"");
    EXPECT_EQ(error("../../passwords.bin"), "enemies/orc.gltf: \"../../passwords.bin\" is no file next to this one or in the same tree");
    EXPECT_EQ(error("/etc/passwords"), "enemies/orc.gltf: \"/etc/passwords\" is no file next to this one or in the same tree");
    EXPECT_EQ(error("C:/passwords"), "enemies/orc.gltf: \"C:/passwords\" is no file next to this one or in the same tree");
    EXPECT_EQ(error("https://example.com/orc.bin"), "enemies/orc.gltf: \"https://example.com/orc.bin\" is no file next to this one or in the same tree");
    EXPECT_EQ(error(""), "enemies/orc.gltf: this file is damaged: a buffer is shorter than it should be");
    EXPECT_EQ(error("a%0Ab\\n%1B.bin"), "enemies/orc.gltf: there is no file \"enemies/a?b??.bin\"") << "It stays in its line.";
}

TEST(Cook, ReadsDataInTheText) {
    Glb glb;
    glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 2, 0}})}})});
    glb.addNode(R"("mesh":0)");
    // The nine numbers of the triangle, from Python
    Sources sources;
    sources.write("a.gltf", glb.json("data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAAEAAAAAA"));
    const Cooked cooked{sources.cook("a.gltf")};
    EXPECT_EQ(cooked.info<MeshInfo>().box.max(), vec3f(1, 0, 2));
    // The same, from a program that writes / as \/
    sources.write("c.gltf", glb.json("data:application\\/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAAEAAAAAA\\/\\/\\/\\/"));
    EXPECT_EQ(sources.error("c.gltf"), "nothing");
    sources.write("b.gltf", glb.json("data:application/octet-stream;base64,AAAA!"));
    EXPECT_EQ(sources.error("b.gltf"), "b.gltf: this file is damaged: the data inside of it is no base64");
}

/// Some values of an accessor can stand somewhere else.
TEST(Cook, ReadsSparseAccessors) {
    Glb glb;
    glb.addView(std::string(200, '\7'));  // The changes are not at the beginning.
    const int positions = glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}});
    const std::vector<vec3f> values{{5, 0, 0}, {5, 5, 0}};
    const std::vector<u8> places{1, 3};
    const int places_view = glb.addView({rAs<const char*>(places.data()), places.size()});
    const int values_view = glb.addView({rAs<const char*>(values.data()), values.size() * sizeof(vec3f)});
    auto& accessor = glb.lists["accessors"][as<usize>(positions)];
    accessor.insert(
        accessor.size() - 1,
        fmt::format(R"(,"sparse":{{"count":2,"indices":{{"bufferView":{},"componentType":5121}},"values":{{"bufferView":{}}}}})", places_view, values_view));
    glb.addMesh({Glb::primitive({{"POSITION", positions}}, glb.addValues(std::vector<u16>{0, 1, 2, 1, 3, 2}))});
    glb.addNode(R"("mesh":0)");
    const Cooked cooked{glb};
    std::vector<vec3f> corners;
    std::ranges::transform(cooked.data<MeshInfo>().positions, std::back_inserter(corners), &inFile);
    std::ranges::sort(corners, [](vec3f a, vec3f b) { return std::pair{a.x, a.y} < std::pair{b.x, b.y}; });
    corners.erase(std::ranges::unique(corners).begin(), corners.end());
    EXPECT_EQ(corners, (std::vector<vec3f>{{0, 0, 0}, {0, 1, 0}, {5, 0, 0}, {5, 5, 0}}));
}

TEST(Cook, ReadsSparseIndices) {
    Glb glb;
    const int positions = glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {5, 5, 0}});
    const int indices = glb.addValues(std::vector<u16>{0, 1, 2});
    const std::vector<u16> value{3};
    const int places_view = glb.addView({"\1", 1});
    const int values_view = glb.addView({rAs<const char*>(value.data()), sizeof(u16)});
    auto& accessor = glb.lists["accessors"][as<usize>(indices)];
    accessor.insert(
        accessor.size() - 1,
        fmt::format(R"(,"sparse":{{"count":1,"indices":{{"bufferView":{},"componentType":5121}},"values":{{"bufferView":{}}}}})", places_view, values_view));
    glb.addMesh({Glb::primitive({{"POSITION", positions}}, indices)});
    glb.addNode(R"("mesh":0)");
    EXPECT_EQ(Cooked{glb}.info<MeshInfo>().box.max(), vec3f(5, 0, 5));
}

/// Nodes that are in no scene are left overs of an editor.
TEST(Cook, OnlyWhatIsInASceneCounts) {
    Glb glb;
    glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 2, 0}})}})}, R"(,"name":"Stone")");
    glb.addNode(R"("name":"Old","mesh":0)");
    glb.addNode(R"("name":"Group","children":[2])");
    glb.addNode(R"("mesh":0)");
    glb.addNode(R"("name":"Second","mesh":0)");
    const auto names = [&] {
        const Cooked cooked{glb};
        std::string ret;
        for (const auto& part : cooked.file.parts()) {
            ret += part.name + " ";
        }
        return ret;
    };
    EXPECT_EQ(names(), "Old Stone Second ");
    glb.more = R"(,"scenes":[{"nodes":[1]},{"nodes":[3]}],"scene":0)";
    EXPECT_EQ(names(), "Stone Second ");
}

TEST(Cook, SaysWhatIsWrongWithAFile) {
    const auto error = [](std::string_view json) {
        Sources sources;
        sources.write("a.gltf", json);
        return sources.error("a.gltf");
    };
    const auto with = [&](std::string_view members) { return error(fmt::format(R"({{"asset":{{"version":"2.0"}},{}}})", members)); };
    EXPECT_EQ(error("Roses are red, violets are blue"), "a.gltf: this is no glTF file, or a damaged one");
    EXPECT_EQ(error(R"({"asset":{"version":"1.0"}})"), "a.gltf: this is glTF 1, and MLE needs glTF 2");
    EXPECT_EQ(error(R"({"asset":{"version":"2.0"}})"), "a.gltf: there is no mesh, no skeleton and no material in this file");
    EXPECT_EQ(with(R"("extensionsUsed":["KHR_draco_mesh_compression"],"extensionsRequired":["KHR_draco_mesh_compression"])"),
              "a.gltf: this file needs KHR_draco_mesh_compression, which MLE cannot read. Export it without that");
    EXPECT_EQ(with(R"("extensionsRequired":["A\nerror: B"])"), "a.gltf: this file needs A?error: B, which MLE cannot read. Export it without that");
    EXPECT_EQ(with(R"("nodes":[{"children":[1]},{"children":[0]}])"), "a.gltf: this file is damaged: a node is a parent of itself");
    EXPECT_EQ(with(R"("nodes":[{"scale":[1e11,1,1],"children":[1]},{"scale":[1e11,1,1]}])"),
              "a.gltf: this file is damaged: a node is infinitely large or far away");
    std::string deep;
    for (int i = 1; i < 600; ++i) {
        deep += fmt::format(R"({{"children":[{}]}},)", i);
    }
    EXPECT_EQ(with(fmt::format(R"("nodes":[{}{{}}])", deep)), "a.gltf: the nodes of this file are nested deeper than 512");

    EXPECT_EQ(with(fmt::format(R"("extras":{}{})", std::string(2000, '['), std::string(2000, ']'))), "a.gltf: this file is damaged");
    EXPECT_EQ(with(fmt::format(R"("extras":"{}\"{}")", std::string(2000, '['), std::string(2000, '{'))),
              "a.gltf: there is no mesh, no skeleton and no material in this file")
        << "Brackets in a text are only a text.";
    EXPECT_EQ(with(fmt::format(R"("extras":[1",{}{}])", std::string(2000, '['), std::string(2000, ']'))), "a.gltf: this file is damaged")
        << "For the parser, this quote belongs to the number.";

    auto cut = orc().bytes();
    cut.resize(cut.size() - 1);
    EXPECT_EQ((Sources{.files = {{"a.glb", cut}}}.error("a.glb")), "a.glb: this is only a part of a glTF file, or a damaged one");
    EXPECT_EQ(Sources{}.error("a.glb"), "a.glb: there is no such file");
    EXPECT_EQ(Sources{}.error("a.txt"), "a.txt: only .glb, .gltf, .png, .jpg and .jpeg can be cooked");
    Sources picture{.files = {{"a.png", png({1, 1}, {vec4u8{255}})}}};
    picture.write("a.png.lua", "return { clips = { Walk = {} } }");
    EXPECT_EQ(picture.error("a.png"), "a.png.lua: a picture has no clips and no sockets");
    const cook::ReadFn fails = [](const std::string&) { return std::unexpected(Result::FAILED_TO_OPEN); };
    EXPECT_EQ(cook::cook("a.glb", fails, {}, Quality::FAST).error(), "a.glb: this file cannot be read");
}
