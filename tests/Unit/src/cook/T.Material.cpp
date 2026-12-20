#include <cstring>

#include "Glb.h"
#include "World.h"

namespace {
using cook::MaterialInfo;
using cook::TextureFormat;
using cook::TextureInfo;

/// A picture where all pixels are the same
Bytes plain(vec4u8 color, vec2u size = {2, 2}) {
    return png(size, std::vector<vec4u8>(usize{size.x} * size.y, color));
}

/// The first pixel of a texture by the number of its part. Pictures as small as in these tests are not compressed.
vec4u8 pixelOf(const Cooked& cooked, u32 part) {
    EXPECT_LT(part, cooked.file.parts().size());
    vec4u8 ret;
    std::memcpy(&ret, cooked.file.data(cooked.file.parts()[part]).data(), sizeof(ret));
    return ret;
}

usize countTextures(const Cooked& cooked) {
    return as<usize>(std::ranges::count(cooked.file.parts(), cook::Kind::TEXTURE, &cook::Part::kind));
}
}  // namespace

TEST(CookMaterial, HasWhatTheFileSays) {
    Glb glb;
    glb.addMaterial(R"("name":"Lava","pbrMetallicRoughness":{"baseColorFactor":[0.1,0.2,0.3,0.4],"metallicFactor":0,"roughnessFactor":0.7},
        "emissiveFactor":[1,0.5,0],"extensions":{"KHR_materials_emissive_strength":{"emissiveStrength":8}},
        "alphaMode":"MASK","alphaCutoff":0.25,"doubleSided":true)");
    glb.addMaterial(R"("name":"Glass","alphaMode":"BLEND")");
    glb.addMaterial("");
    const Cooked cooked{glb};
    const auto& lava = cooked.info<MaterialInfo>("Lava");
    EXPECT_EQ(lava.base_color, vec4f(0.1F, 0.2F, 0.3F, 0.4F));
    EXPECT_EQ(lava.metallic, 0.0F);
    EXPECT_EQ(lava.roughness, 0.7F);
    EXPECT_EQ(lava.emissive, vec3f(8, 4, 0));
    EXPECT_EQ(lava.alpha, MaterialInfo::Alpha::MASK);
    EXPECT_EQ(lava.alpha_cutoff, 0.25F);
    EXPECT_TRUE(lava.double_sided);
    EXPECT_EQ(lava.base_color_texture, cook::NONE);
    EXPECT_EQ(cooked.info<MaterialInfo>("Glass").alpha, MaterialInfo::Alpha::BLEND);
    // Nothing at all is white metal, because glTF wants it so.
    const auto& nothing = cooked.info<MaterialInfo>("Material");
    EXPECT_EQ(nothing.base_color, vec4f(1.0F));
    EXPECT_EQ(nothing.metallic, 1.0F);
    EXPECT_EQ(nothing.emissive, vec3f(0.0F));
    EXPECT_EQ(nothing.alpha, MaterialInfo::Alpha::OPAQUE);
}

TEST(CookMaterial, AMaterialCanComeFromTheGame) {
    Sources sources{.files = {{"model.glb", cube(R"("name":"Hair")").bytes()}}};
    EXPECT_EQ(Cooked{sources.cook("model.glb")}.info<MaterialInfo>("Hair").replaced_by, "");
    sources.write("model.glb.lua", "return { materials = { Hair = \"materials/witch_hair\" } }");
    EXPECT_EQ(Cooked{sources.cook("model.glb")}.info<MaterialInfo>("Hair").replaced_by, "materials/witch_hair");
    sources.write("model.glb.lua", "return {\n    materials = {\n        Hiar = \"materials/witch_hair\" } }");
    EXPECT_EQ(sources.error("model.glb"), "model.glb.lua:3: materials.Hiar: there is no material \"Hiar\", did you mean \"Hair\"? There are: Hair");
}

TEST(CookMaterial, TexturesHaveTheNameOfTheirRole) {
    Glb glb;
    const int color = glb.addPicture(plain({10, 20, 30, 40}));
    const int light = glb.addPicture(plain({50, 60, 70, 255}));
    const int bumps = glb.addPicture(plain({128, 128, 255, 255}));
    const auto material = [&](std::string_view alpha) {
        return fmt::format(R"("name":"Bow","pbrMetallicRoughness":{{"baseColorTexture":{{"index":{}}}}},"emissiveTexture":{{"index":{}}},
                              "normalTexture":{{"index":{},"scale":0.5}},"alphaMode":"{}")",
                           color, light, bumps, alpha);
    };
    glb.addMaterial(material("BLEND"));
    const Cooked cooked{glb};
    const auto& bow = cooked.info<MaterialInfo>("Bow");
    const auto parts = cooked.file.parts();
    EXPECT_EQ(parts[bow.base_color_texture].name, "baseColor");
    EXPECT_EQ(parts[bow.emissive_texture].name, "emissive");
    EXPECT_EQ(parts[bow.normal_texture].name, "normal");
    EXPECT_EQ(bow.orm_texture, cook::NONE);
    EXPECT_EQ(bow.normal_scale, 0.5F);
    EXPECT_EQ(cooked.info<TextureInfo>("baseColor").format, TextureFormat::RGBA8_SRGB);
    EXPECT_EQ(cooked.info<TextureInfo>("normal").format, TextureFormat::RGBA8);
    EXPECT_FALSE(cooked.info<TextureInfo>("baseColor").premultiplied);
    EXPECT_EQ(pixelOf(cooked, bow.base_color_texture), vec4u8(10, 20, 30, 40));

    // The alpha of an opaque one means nothing. With two materials, their names come first.
    glb.lists["materials"].clear();
    glb.addMaterial(material("OPAQUE"));
    glb.addMaterial(R"("name":"String")");
    const Cooked opaque{glb};
    const auto part = opaque.info<MaterialInfo>("Bow").base_color_texture;
    EXPECT_EQ(opaque.file.parts()[part].name, "Bow.baseColor");
    EXPECT_EQ(pixelOf(opaque, part), vec4u8(10, 20, 30, 255));
}

/// One picture for the three, whatever the file has. What is not there does nothing.
TEST(CookMaterial, OcclusionRoughnessAndMetalAreOnePicture) {
    const auto cook = [](std::string_view members) {
        Glb glb;
        glb.addPicture(plain({1, 2, 3, 4}));
        glb.addPicture(plain({5, 6, 7, 8}, {3, 1}));
        glb.addMaterial(members);
        return Cooked{glb};
    };
    const auto pixel = [](const Cooked& cooked) { return pixelOf(cooked, cooked.info<MaterialInfo>().orm_texture); };
    const auto roughness = R"("pbrMetallicRoughness":{"metallicRoughnessTexture":{"index":0}})";
    EXPECT_EQ(pixel(cook(roughness)), vec4u8(255, 2, 3, 255));
    EXPECT_EQ(pixel(cook(fmt::format(R"({},"occlusionTexture":{{"index":0}})", roughness))), vec4u8(1, 2, 3, 255));
    const auto both = cook(fmt::format(R"({},"occlusionTexture":{{"index":1,"strength":0.5}})", roughness));
    EXPECT_EQ(pixel(both), vec4u8(5, 2, 3, 255));
    EXPECT_EQ(both.info<MaterialInfo>().occlusion_strength, 0.5F);
    EXPECT_EQ(pixel(cook(R"("occlusionTexture":{"index":1})")), vec4u8(5, 255, 255, 255));
}

/// Occlusion is often painted finer than the rest. Neither of the two loses anything.
TEST(CookMaterial, TheFinerPictureSaysHowLargeTheResultIs) {
    Glb glb;
    glb.addPicture(png({1, 2}, {{0, 10, 20, 255}, {0, 30, 40, 255}}));
    glb.addPicture(png({2, 1}, {{1, 0, 0, 255}, {2, 0, 0, 255}}));
    glb.addMaterial(R"("pbrMetallicRoughness":{"metallicRoughnessTexture":{"index":0}},"occlusionTexture":{"index":1})");
    const Cooked cooked{glb};
    const auto& info = cooked.info<TextureInfo>("orm");
    ASSERT_EQ(vec2u(info.width, info.height), vec2u(2, 2));
    std::array<vec4u8, 4> pixels{};
    std::memcpy(pixels.data(), cooked.file.data(*cooked.part<TextureInfo>("orm")).data(), sizeof(pixels));
    EXPECT_EQ(pixels, (std::array<vec4u8, 4>{{{1, 10, 20, 255}, {2, 10, 20, 255}, {1, 30, 40, 255}, {2, 30, 40, 255}}}));
}

TEST(CookMaterial, TheSamePictureIsThereOnce) {
    Glb glb;
    const int picture = glb.addPicture(plain({9, 9, 9, 255}));
    glb.add("textures", R"("source":0)");  // Another texture with the same picture
    for (const int texture : {picture, 1}) {
        glb.addMaterial(fmt::format(R"("pbrMetallicRoughness":{{"baseColorTexture":{{"index":{}}}}},"emissiveTexture":{{"index":{}}})", texture, texture));
    }
    const Cooked cooked{glb};
    EXPECT_EQ(countTextures(cooked), 1U);
    EXPECT_EQ(cooked.info<MaterialInfo>("Material").base_color_texture, cooked.info<MaterialInfo>("Material.2").emissive_texture);

    // The same picture in another file, with another name, can be recognised.
    Glb other;
    other.addPicture(plain({1, 1, 1, 255}));
    other.addPicture(plain({9, 9, 9, 255}));
    other.addMaterial(R"("emissiveTexture":{"index":1})");
    EXPECT_EQ(Cooked{other}.part<TextureInfo>("emissive")->hash, cooked.part<TextureInfo>()->hash);
}

/// Then nobody looks for the mistake in the renderer.
TEST(CookMaterial, WarnsAboutExtensionsThatAreLeftOut) {
    Glb glb;
    glb.addMaterial(R"("extensions":{"KHR_materials_pbrSpecularGlossiness":{"diffuseFactor":[1,0,0,1]}})");
    glb.more = R"(,"extensionsUsed":["KHR_materials_pbrSpecularGlossiness","KHR_materials_ior"])";
    const Log log;
    const Cooked cooked{glb};
    EXPECT_EQ(log.text(), "model.glb: this file uses KHR_materials_pbrSpecularGlossiness, which is left out, so it looks different\n");
}

TEST(CookMaterial, BrokenPicturesSayWhoNeedsThem) {
    Glb glb;
    glb.addPicture({'G', 'I', 'F'});
    glb.addMaterial(R"("name":"Bow","emissiveTexture":{"index":0})");
    const auto error = [&] { return Sources{.files = {{"a.glb", glb.bytes()}}}.error("a.glb"); };
    EXPECT_EQ(error(), "a.glb: the material \"Bow\", emissive: the picture is neither a PNG nor a JPEG file");
    glb.lists["textures"][0] = R"({"extensions":{"EXT_texture_webp":{"source":0}}})";
    EXPECT_EQ(error(), "a.glb: the material \"Bow\", emissive: the picture has a format that MLE cannot read. Export it as PNG or JPEG");
}
