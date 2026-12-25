#include <cstring>
#include <functional>

#include "Glb.h"
#include "mle/cook/Builder.h"
#include "mle/cook/Describe.h"

namespace {
using cook::ClipInfo;
using cook::File;
using cook::MaterialInfo;
using cook::MeshInfo;
using cook::PartInfo;
using cook::SkeletonInfo;
using cook::TextureInfo;

/// A small cooked file with a part of each kind, built by hand: a triangle on a skeleton with two joints
struct Parts {
    MeshInfo mesh{.skeleton = 1,
                  .vertices = 3,
                  .indices = 3,
                  .errors = {0.0F},
                  .submeshes = {{.material = 4, .vertices = 3, .lods = {{.indices = 3}}}},
                  .sockets = {{.name = "sword", .joint = 1}, {.name = "tip"}}};
    std::vector<MeshInfo::Skin> skin = std::vector<MeshInfo::Skin>(3, {.joints = {1, 0, 0, 0}, .weights = {255, 0, 0, 0}});
    std::vector<u16> indices{0, 1, 2};
    SkeletonInfo skeleton{.joints = {{}, {.name = "Hand", .parent = 0}}};
    ClipInfo clip{.skeleton = 1, .joints = 2, .duration = 1.0F, .frames = 2, .columns = 1, .events = {{.time = 0.5F, .name = "hit"}}};
    u32 last_column = 0;  // Of the last track
    TextureInfo texture{.width = 4, .height = 2, .mips = 3};
    MaterialInfo material{.base_color_texture = 3};
    usize missing = 0;  // Bytes at the end of the data of every part

    [[nodiscard]] Bytes bytes() const {
        cook::Builder builder;
        const auto add = [&](const std::string& name, const PartInfo& info, const auto&... arrays) {
            Bytes data;
            (cook::append(data, arrays), ...);
            data.resize(data.size() - std::min(missing, data.size()));
            builder.add(name, info, std::move(data));
        };
        // The arrays are as long as the facts say, so that only the wrong number itself is wrong.
        const auto some = [](usize count) { return std::min(count, usize{1000}); };
        add("Orc", mesh, std::vector<vec3f>(some(mesh.vertices)), std::vector<MeshInfo::Attributes>(some(mesh.vertices)), skin, indices);
        add("Skeleton", skeleton, std::vector<std::array<vec4f, 3>>(skeleton.joints.size()));
        std::vector<ClipInfo::Track> tracks(usize{clip.joints} * 3, {.column = 0});
        tracks.back().column = last_column;
        add("Walk", clip, tracks, std::vector<vec4<u16>>(usize{clip.frames} * clip.columns));
        add("baseColor", texture, std::vector<u8>(32), std::vector<u8>(8), std::vector<u8>(4));
        add("Skin", material);
        return builder.finish(5, cook::Quality::FAST, {{.name = "orc.glb", .hash = 6}, {.name = "orc.glb.lua"}});
    }
};

std::string errorOf(std::span<const u8> bytes) {
    const auto file_r = File::open(bytes);
    return file_r ? "nothing" : file_r.error();
}
std::string errorWith(const std::function<void(Parts&)>& change) {
    Parts parts;
    change(parts);
    return errorOf(parts.bytes());
}
}  // namespace

/// What a game wants to know without loading is there after a few KB.
TEST(CookedFile, TheFrontHasAllFacts) {
    const auto bytes = Parts{}.bytes();
    const auto whole_r = File::open(bytes);
    ASSERT_TRUE(whole_r.has_value());
    const auto file_r = File::open(std::span{bytes}.first(as<usize>(whole_r->parts()[0].offset)));
    ASSERT_TRUE(file_r.has_value()) << file_r.error();
    EXPECT_EQ(file_r->parts().size(), 5U);
    const auto* const clip = file_r->find("Walk", cook::Kind::CLIP);
    ASSERT_NE(clip, nullptr);
    EXPECT_EQ(std::get<ClipInfo>(clip->info).events.at(0).name, "hit");
    EXPECT_TRUE(file_r->data(*clip).empty());
    EXPECT_FALSE(whole_r->data(*clip).empty());
    EXPECT_TRUE(file_r->isIntact(*clip, whole_r->data(*clip)));
    EXPECT_FALSE(file_r->isIntact(*clip, whole_r->data(*file_r->find("Orc", cook::Kind::MESH))));
    EXPECT_EQ(file_r->sources()[0].name, "orc.glb");
    EXPECT_EQ(file_r->sourceHash(), 5U);
}

TEST(CookedFile, ReadsNoMoreThanTheFront) {
    for (const usize joints : {usize{2}, usize{250}}) {
        Parts parts;
        parts.skeleton.joints.resize(joints, {.name = "A joint with a long name", .parent = 0});
        parts.clip.joints = as<u32>(joints);
        const auto bytes = parts.bytes();
        ASSERT_EQ(errorOf(bytes), "nothing");
        OpenFile file{bytes};
        const auto front_r = File::readFront(file);
        ASSERT_TRUE(front_r.has_value());
        EXPECT_TRUE(front_r->size() <= 4096 || front_r->size() <= as<usize>(File::open(bytes)->parts()[0].offset));
        const auto file_r = File::open(*front_r);
        ASSERT_TRUE(file_r.has_value()) << file_r.error();
        EXPECT_EQ(std::get<SkeletonInfo>(file_r->parts()[1].info).joints.size(), joints);
    }
}

TEST(CookedFile, EveryChangedByteIsFound) {
    const auto bytes = Parts{}.bytes();
    ASSERT_EQ(errorOf(bytes), "nothing");
    const auto file_r = File::open(bytes);
    cook::Header header;
    std::memcpy(&header, bytes.data(), sizeof(header));
    for (usize i = 0; i < bytes.size(); ++i) {
        auto damaged = bytes;
        damaged[i] ^= 0x10U;
        // Between two parts there are zeros that nobody reads.
        const bool is_used =
            i < header.front_size || std::ranges::any_of(file_r->parts(), [&](const auto& part) { return i >= part.offset && i < part.offset + part.size; });
        EXPECT_EQ(errorOf(damaged) != "nothing", is_used) << i;
    }
    for (usize size = 0; size < bytes.size(); size += 7) {
        const auto cut_r = File::open(std::span{bytes}.first(size));
        EXPECT_TRUE(!cut_r || cut_r->data(cut_r->parts()[0]).empty()) << size;
    }
    auto longer = bytes;
    longer.push_back(0);
    EXPECT_EQ(errorOf(longer), "this file is damaged");
}

TEST(CookedFile, SaysWhatIsWrong) {
    auto bytes = Parts{}.bytes();
    EXPECT_EQ(errorOf({}), "this is no cooked file, or only a part of one");
    EXPECT_EQ(errorOf(Bytes(100)), "this is no cooked file, or only a part of one");
    EXPECT_EQ(errorOf(std::span{bytes}.first(100)), "this is no cooked file, or only a part of one");
    const auto* const other_version = "another version of MLE has made this file, so it has to be cooked again";
    bytes[4] = 9;
    EXPECT_EQ(errorOf(bytes), other_version);

    // Its facts have another form, so nobody can read them.
    bytes = Parts{}.bytes();
    bytes[sizeof(cook::Header)] ^= 4U;                                // The version of meshes
    bytes[sizeof(cook::Header) + sizeof(cook::KIND_VERSIONS)] = 200;  // The number of sources
    cook::Header header;
    std::memcpy(&header, bytes.data(), sizeof(header));
    header.content_hash = cook::hashOf(header, std::span{bytes}.subspan(sizeof(header), header.front_size - sizeof(header)));
    std::memcpy(bytes.data(), &header, sizeof(header));
    EXPECT_EQ(errorOf(bytes), other_version);
}

/// Somebody may write a file by hand, with the right hashes. No number in it may lead out of its data.
TEST(CookedFile, NumbersThatDoNotFitAreDamage) {
    EXPECT_EQ(errorWith([](Parts&) {}), "nothing");
    const std::vector<std::function<void(Parts&)>> changes{
        [](Parts& p) { p.missing = 1; },
        [](Parts& p) {
            p.mesh.vertices = 2;
            p.skin.pop_back();
        },
        [](Parts& p) { p.mesh.vertices = 0xFFFFFFFF; },
        [](Parts& p) { p.mesh.indices = 0xFFFFFFFF; },
        [](Parts& p) { p.mesh.skeleton = 0; },
        [](Parts& p) { p.mesh.skeleton = 5; },
        [](Parts& p) { p.mesh.skeleton = cook::NONE; },
        [](Parts& p) {
            p.mesh.errors.clear();
            p.mesh.submeshes[0].lods.clear();
        },
        [](Parts& p) {
            p.mesh.errors.resize(5);
            p.mesh.submeshes[0].lods.resize(5);
        },
        [](Parts& p) { p.mesh.submeshes[0].material = 0; },
        [](Parts& p) { p.mesh.submeshes.push_back(p.mesh.submeshes[0]); },
        [](Parts& p) { p.mesh.submeshes[0].first_vertex = 1; },
        [](Parts& p) { p.mesh.submeshes[0].first_vertex = 0xFFFFFFFF; },
        [](Parts& p) { p.mesh.submeshes[0].vertices = 2; },
        [](Parts& p) { p.mesh.submeshes[0].lods.clear(); },
        [](Parts& p) { p.mesh.submeshes[0].lods[0].indices = 2; },
        [](Parts& p) { p.mesh.submeshes[0].lods[0].indices = 6; },
        [](Parts& p) { p.mesh.submeshes[0].lods[0].first_index = 0xFFFFFFFE; },
        [](Parts& p) { p.indices[2] = 3; },
        [](Parts& p) { p.skin[1].joints.w = 2; },
        [](Parts& p) { p.skeleton.joints[1].parent = 1; },
        [](Parts& p) { p.skeleton.joints[0].parent = 0; },
        [](Parts& p) { p.skeleton.joints.clear(); },
        [](Parts& p) { p.skeleton.joints.resize(300, {.parent = 0}); },
        [](Parts& p) { p.mesh.sockets[0].joint = 2; },
        [](Parts& p) { p.clip.skeleton = cook::NONE; },
        [](Parts& p) { p.clip.joints = 3; },
        [](Parts& p) { p.clip.frames = 0; },
        [](Parts& p) { p.clip.duration = inf<f32>(); },
        [](Parts& p) { p.clip.columns = 0; },
        [](Parts& p) { p.last_column = 1; },
        [](Parts& p) { p.texture.width = 0; },
        [](Parts& p) { p.texture.width = 0x80000004; },
        [](Parts& p) { p.texture.mips = 4; },
        [](Parts& p) { p.texture.mips = 0; },
        [](Parts& p) { *rAs<u8*>(&p.texture.format) = 6; },
        [](Parts& p) { p.material.base_color_texture = 4; },
        [](Parts& p) { *rAs<u8*>(&p.material.alpha) = 3; },
    };
    for (usize i = 0; i < changes.size(); ++i) {
        EXPECT_EQ(errorWith(changes[i]), "this file is damaged") << "change " << i;
    }
}

/// Otherwise a small file could have the same megabytes a hundred thousand times.
TEST(CookedFile, PartsDoNotLieOnEachOther) {
    cook::Builder builder;
    const TextureInfo info{.width = 2, .height = 2};
    builder.add("a", info, Bytes(16));
    builder.add("b", info, Bytes(16));
    auto bytes = builder.finish(5, cook::Quality::FAST, {{.name = "a.png", .hash = 6}});
    const auto file_r = File::open(bytes);
    ASSERT_TRUE(file_r.has_value()) << file_r.error();
    const u64 first = file_r->parts()[0].offset;
    const u64 second = file_r->parts()[1].offset;
    std::memcpy(&*std::ranges::search(bytes, std::span{rAs<const u8*>(&second), sizeof(second)}).begin(), &first, sizeof(first));
    cook::Header header;
    std::memcpy(&header, bytes.data(), sizeof(header));
    header.content_hash = cook::hashOf(header, std::span{bytes}.subspan(sizeof(header), header.front_size - sizeof(header)));
    std::memcpy(bytes.data(), &header, sizeof(header));
    EXPECT_EQ(errorOf(bytes), "this file is damaged");
}

TEST(CookedFile, HelpsWithNames) {
    const auto bytes = Parts{}.bytes();
    const auto file = File::open(bytes).value_or(File{});
    EXPECT_EQ(file.find("", cook::Kind::MESH)->name, "Orc") << "The first one of its kind";
    EXPECT_EQ(file.find("Orc", cook::Kind::CLIP), nullptr);
    EXPECT_EQ(file.whyMissing("Wlk", cook::Kind::CLIP), "there is no clip \"Wlk\", did you mean \"Walk\"? There are: Walk");
}

TEST(CookedFile, PartsWithTheSameNameGetNumbers) {
    cook::Builder builder;
    for (const auto* const name : {"a", "a", "a.3", "a", "a.3", ""}) {
        builder.add(name, MaterialInfo{});
    }
    builder.add("a", SkeletonInfo{});
    std::vector<std::string> names;
    std::ranges::transform(builder.parts(), std::back_inserter(names), &cook::Part::name);
    EXPECT_EQ(names, (std::vector<std::string>{"a", "a.2", "a.3", "a.4", "a.3.2", "", "a"}));
}

/// MLECook list prints it.
TEST(CookedFile, CanBeDescribed) {
    const auto bytes = Parts{}.bytes();
    EXPECT_EQ(cook::describe(*File::open(bytes)),
              "1 KB, fast, made of orc.glb\n"
              "  mesh      Orc: 150 B, 1 triangles, 3 vertices, size [0, 0, 0], skeleton Skeleton, materials Skin\n"
              "            socket sword at Hand\n"
              "            socket tip at [0, 0, 0]\n"
              "  skeleton  Skeleton: 96 B, 1 joints: Hand\n"
              "  clip      Walk: 240 B, 1.000 s, 2 frames, loops, skeleton Skeleton\n"
              "            event hit at 0.500 s\n"
              "  texture   baseColor: 52 B, 4 x 2, RGBA8, 3 mips\n"
              "  material  Skin: color [1, 1, 1, 1], metallic 1, roughness 1, opaque, baseColor\n");
}
