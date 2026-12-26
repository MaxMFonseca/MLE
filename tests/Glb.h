#pragma once

#include <spdlog/fmt/ranges.h>
#include <stb_image_write.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <expected>
#include <map>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/cook/Cook.h"

/// A glTF file that a test writes itself. The functions take what stands between the braces of the JSON, and return the number of the new thing.
struct Glb {
    std::map<std::string, std::vector<std::string>> lists;
    std::string more;  // At the end of the JSON, for example ,"scenes":[...]
    std::string bin;

    int add(const std::string& list, std::string_view members) {
        lists[list].push_back(fmt::format("{{{}}}", members));
        return as<int>(lists[list].size() - 1);
    }
    int addNode(std::string_view members) { return add("nodes", members); }
    int addMaterial(std::string_view members) { return add("materials", members); }

    int addView(std::string_view bytes) {
        bin.resize((bin.size() + 3) / 4 * 4);
        const auto begin = bin.size();
        bin += bytes;
        return add("bufferViews", fmt::format(R"("buffer":0,"byteOffset":{},"byteLength":{})", begin, bytes.size()));
    }
    /// An accessor with all these values
    template <typename T>
    int addValues(const std::vector<T>& values, std::string_view members = "") {
        using Number = decltype(first(T{}));
        constexpr int COMPONENT = std::is_same_v<Number, f32> ? 5126 : std::is_same_v<Number, u8> ? 5121 : std::is_same_v<Number, u16> ? 5123 : 5125;
        constexpr auto IS = [](usize count) { return sizeof(T) == count * sizeof(Number); };
        constexpr std::string_view TYPE = IS(1) ? "SCALAR" : IS(2) ? "VEC2" : IS(3) ? "VEC3" : IS(4) ? "VEC4" : "MAT4";
        const int view = addView({rAs<const char*>(values.data()), values.size() * sizeof(T)});
        return add("accessors", fmt::format(R"("bufferView":{},"componentType":{},"type":"{}","count":{}{})", view, COMPONENT, TYPE, values.size(), members));
    }
    /// Returns the number of a texture.
    int addPicture(const Bytes& png) {
        const int view = addView({rAs<const char*>(png.data()), png.size()});
        const int image = add("images", fmt::format(R"("bufferView":{},"mimeType":"image/png")", view));
        return add("textures", fmt::format(R"("source":{})", image));
    }

    /// For a mesh: attributes like {{"POSITION", 0}} with accessors, the accessor with the indices or -1, and more, for example ,"mode":5
    static std::string primitive(const std::vector<std::pair<std::string, int>>& attributes, int indices = -1, std::string_view members = "") {
        std::vector<std::string> list;
        std::ranges::transform(attributes, std::back_inserter(list), [](const auto& a) { return fmt::format(R"("{}":{})", a.first, a.second); });
        return fmt::format(R"({{"attributes":{{{}}}{}{}}})", fmt::join(list, ","), indices >= 0 ? fmt::format(R"(,"indices":{})", indices) : "", members);
    }
    int addMesh(const std::vector<std::string>& primitives, std::string_view members = "") {
        return add("meshes", fmt::format(R"("primitives":[{}]{})", fmt::join(primitives, ","), members));
    }

    [[nodiscard]] std::string json(std::string_view uri = "") const {
        std::string ret = R"({"asset":{"version":"2.0"})";
        for (const auto& [name, things] : lists) {
            ret += fmt::format(R"(,"{}":[{}])", name, fmt::join(things, ","));
        }
        if (!bin.empty()) {
            ret += fmt::format(R"(,"buffers":[{{"byteLength":{}{}}}])", bin.size(), uri.empty() ? "" : fmt::format(R"(,"uri":"{}")", uri));
        }
        return ret + more + "}";
    }
    [[nodiscard]] Bytes bytes() const { return pack(json(), bin); }
    static Bytes pack(std::string json, std::string bin) {
        json.resize((json.size() + 3) / 4 * 4, ' ');
        bin.resize((bin.size() + 3) / 4 * 4);
        std::string ret;
        const auto number = [&](usize n) { ret.append({as<char>(n), as<char>(n >> 8U), as<char>(n >> 16U), as<char>(n >> 24U)}); };
        ret += "glTF";
        number(2);
        number(12 + 8 + json.size() + 8 + bin.size());
        number(json.size());
        ret += "JSON" + json;
        number(bin.size());
        ret += std::string{"BIN\0", 4} + bin;
        return {ret.begin(), ret.end()};
    }

  private:
    template <typename T>
    static auto first(const T& v) {
        if constexpr (std::is_same_v<T, mat4f>) {
            return v[0][0];
        } else if constexpr (requires { v.x; }) {
            return v.x;
        } else {
            return v;
        }
    }
};

/// Lets stb write into some Bytes.
inline void appendTo(void* bytes, void* data, int count) {
    as<Bytes*>(bytes)->insert(as<Bytes*>(bytes)->end(), as<u8*>(data), as<u8*>(data) + count);
}

/// The bytes of a PNG file
inline Bytes png(vec2u size, const std::vector<vec4u8>& pixels) {
    Bytes ret;
    stbi_write_png_to_func(&appendTo, &ret, as<int>(size.x), as<int>(size.y), 4, pixels.data(), as<int>(size.x * 4));
    return ret;
}
inline Bytes jpeg(vec2u size, const std::vector<vec4u8>& pixels) {
    Bytes ret;
    stbi_write_jpg_to_func(&appendTo, &ret, as<int>(size.x), as<int>(size.y), 4, pixels.data(), 95);
    return ret;
}

/// From the axes of the engine back to those of a glTF file, so that a test can compare with what it has written
constexpr mat4f TO_FILE{{1, 0, 0, 0}, {0, 0, -1, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}};
inline vec3f inFile(vec3f v) {
    return vec3f{v.x, v.z, -v.y} + 0.0F;  // Without -0
}

/// A model with something of every kind: a wavy piece of cloth with a skeleton, a clip, a material and a picture
inline Glb orc(u16 side = 30, vec2u picture = {100, 80}) {
    Glb glb;
    const usize count = usize{side} * side;
    std::vector<vec3f> positions(count);
    std::vector<vec2f> uvs(count);
    const std::vector<vec4<u16>> joints(count, {0, 1, 0, 0});
    std::vector<vec4f> weights(count);
    std::vector<u16> indices;
    for (usize i = 0; i < count; ++i) {
        const vec2u at{i % side, i / side};
        uvs[i] = vec2f{at} / as<f32>(side - 1);
        positions[i] = {uvs[i], std::sin(uvs[i].x * 6.0F) * 0.2F};
        weights[i] = {uvs[i].y, 1.0F - uvs[i].y, 0.0F, 0.0F};
        if (at.x + 1 < side && at.y + 1 < side) {
            std::ranges::transform(std::array{0, 1, int{side}, 1, side + 1, int{side}}, std::back_inserter(indices),
                                   [&](int k) { return as<u16>(as<int>(i) + k); });
        }
    }
    std::vector<vec4u8> pixels(usize{picture.x} * picture.y);
    for (u32 i = 0; i < pixels.size(); ++i) {
        pixels[i] = {i % 256, i / picture.x, i % picture.x, 255};
    }
    glb.addPicture(png(picture, pixels));
    glb.addMaterial(R"("name":"Skin","pbrMetallicRoughness":{"baseColorTexture":{"index":0}},"normalTexture":{"index":0})");
    glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(positions)},
                                 {"TEXCOORD_0", glb.addValues(uvs)},
                                 {"JOINTS_0", glb.addValues(joints)},
                                 {"WEIGHTS_0", glb.addValues(weights)}},
                                glb.addValues(indices), R"(,"material":0)")});
    glb.addNode(R"("name":"Hips","children":[1])");
    glb.addNode(R"("name":"Spine","translation":[0,1,0])");
    glb.addNode(R"("name":"Orc","mesh":0,"skin":0)");
    glb.add("skins", fmt::format(R"("name":"Orc","joints":[0,1],"inverseBindMatrices":{})", glb.addValues(std::vector<mat4f>(2, mat4f{1.0F}))));
    const int times = glb.addValues(std::vector<f32>{0.0F, 0.3F, 1.0F});
    const int turns = glb.addValues(std::vector<vec4f>{{0, 0, 0, 1}, {0.6F, 0, 0, 0.8F}, {0, 0, 0, 1}});
    glb.add("animations",
            fmt::format(R"("name":"Bow","channels":[{{"sampler":0,"target":{{"node":1,"path":"rotation"}}}}],"samplers":[{{"input":{},"output":{}}}])", times,
                        turns));
    return glb;
}

/// A square with these corners in the axes of the engine, against the clock when somebody looks at its front
struct Square {
    vec3f middle;
    vec3f right;  // From the middle to the side, for u
    vec3f down;   // For v
};
/// Adds them with a material of their own, the members of its JSON, and returns the primitive for a mesh.
inline std::string addSquares(Glb& glb, const std::vector<Square>& list, std::string_view material) {
    std::vector<vec3f> positions;
    std::vector<vec3f> normals;
    std::vector<vec2f> uvs;
    std::vector<u16> indices;
    for (const auto& [middle, right, down] : list) {
        const auto first = positions.size();
        for (const vec2f at : {vec2f{0, 0}, {0, 1}, {1, 1}, {1, 0}}) {
            positions.push_back(inFile(middle + (right * ((at.x * 2.0F) - 1.0F)) + (down * ((at.y * 2.0F) - 1.0F))));
            normals.push_back(inFile(glm::normalize(glm::cross(down, right))));
            uvs.push_back(at);
        }
        std::ranges::transform(std::array{0, 1, 2, 0, 2, 3}, std::back_inserter(indices), [&](int i) { return as<u16>(first + i); });
    }
    return Glb::primitive({{"POSITION", glb.addValues(positions)}, {"NORMAL", glb.addValues(normals)}, {"TEXCOORD_0", glb.addValues(uvs)}},
                          glb.addValues(indices), fmt::format(R"(,"material":{})", glb.addMaterial(material)));
}
inline Glb squares(const std::vector<Square>& list, std::string_view material) {
    Glb glb;
    glb.addMesh({addSquares(glb, list, material)});
    glb.addNode(R"("name":"Squares","mesh":0)");
    return glb;
}
/// From -1 to 1 on each axis
inline Glb cube(std::string_view material) {
    std::vector<Square> sides;
    for (const vec3f normal : {vec3f{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}) {
        const vec3f right{normal.y, normal.z, normal.x};
        sides.push_back({.middle = normal, .right = right, .down = glm::cross(right, normal)});
    }
    return squares(sides, material);
}

/// A cube on a joint "Arm" that has a joint "Body" below it. Three quarters of each corner move with the arm, and the rest with the body.
/// Clips of one second, all with constant speed: "Right" moves the arm by 4 along x, "Up" by 4 along z, and "Turn" turns it by a quarter around z. "Walk"
/// moves the body by 4 along x, and the arm goes with it. "Grow" makes the arm four times as large.
inline Glb robot(std::string_view material) {
    Glb glb = cube(material);
    const auto corners = 24U;
    const auto joints = glb.addValues(std::vector<vec4<u16>>(corners, {0, 1, 0, 0}));
    const auto weights = glb.addValues(std::vector<vec4f>(corners, {0.25F, 0.75F, 0.0F, 0.0F}));
    auto& mesh = glb.lists["meshes"].at(0);
    mesh.insert(mesh.find(R"("POSITION")"), fmt::format(R"("JOINTS_0":{},"WEIGHTS_0":{},)", joints, weights));
    glb.lists["nodes"].clear();
    glb.addNode(R"("name":"Robot","mesh":0,"skin":0)");
    glb.addNode(R"("name":"Body","children":[2])");
    glb.addNode(R"("name":"Arm")");
    glb.addNode(R"("name":"Rig","translation":[0,-1,0],"children":[1])");  // The joints are one below the middle of the cube.
    const mat4f up{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 1, 0, 1}};
    glb.add("skins", fmt::format(R"("name":"Robot","joints":[1,2],"inverseBindMatrices":{})", glb.addValues(std::vector<mat4f>(2, up))));
    const int times = glb.addValues(std::vector<f32>{0.0F, 1.0F});
    const auto clip = [&](std::string_view name, std::string_view path, int values, int node = 2) {
        glb.add("animations",
                fmt::format(R"("name":"{}","channels":[{{"sampler":0,"target":{{"node":{},"path":"{}"}}}}],"samplers":[{{"input":{},"output":{}}}])", name,
                            node, path, times, values));
    };
    const f32 half = std::numbers::sqrt2_v<f32> / 2.0F;
    clip("Right", "translation", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {4, 0, 0}}));
    clip("Walk", "translation", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {4, 0, 0}}), 1);
    clip("Grow", "scale", glb.addValues(std::vector<vec3f>{{1, 1, 1}, {4, 4, 4}}));
    clip("Up", "translation", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {0, 4, 0}}));
    clip("Turn", "rotation", glb.addValues(std::vector<vec4f>{{0, 0, 0, 1}, {0, half, 0, half}}));
    return glb;
}

/// Sources in memory
struct Sources {
    std::map<std::string, Bytes> files;

    void write(const std::string& name, std::string_view text) { files[name] = Bytes(text.begin(), text.end()); }
    [[nodiscard]] cook::ReadFn read() const {
        return [this](const std::string& name) {
            const auto it = files.find(name);
            return it != files.end() ? Expected<Bytes>{it->second} : std::unexpected(Result::NOT_FOUND);
        };
    }
    [[nodiscard]] cook::HashFn hash() const {
        return [this](const std::string& name) {
            const auto it = files.find(name);
            return it != files.end() ? cook::hashOfSource(it->second) : 0;
        };
    }
    [[nodiscard]] std::expected<Bytes, std::string> cook(const std::string& name, const cook::Rules& rules = {},
                                                         cook::Quality quality = cook::Quality::FAST) const {
        return cook::cook(name, read(), rules, quality);
    }
    /// What is wrong with a source
    [[nodiscard]] std::string error(const std::string& name) const {
        const auto bytes_r = cook(name);
        return bytes_r ? "nothing" : bytes_r.error();
    }
};

/// A cooked file and its bytes
struct Cooked {
    Bytes bytes;
    cook::File file;

    explicit Cooked(std::expected<Bytes, std::string> bytes_r) {
        EXPECT_TRUE(bytes_r.has_value()) << bytes_r.error_or("");
        bytes = std::move(bytes_r).value_or(Bytes{});
        auto file_r = cook::File::open(bytes);
        EXPECT_TRUE(file_r.has_value()) << file_r.error_or("");
        file = std::move(file_r).value_or(cook::File{});
    }
    explicit Cooked(const Glb& glb) :
        Cooked(Sources{.files = {{"model.glb", glb.bytes()}}}.cook("model.glb")) {}

    template <typename Info>
    [[nodiscard]] const cook::Part* part(std::string_view name = "") const {
        const auto kind = as<cook::Kind>(cook::PartInfo{Info{}}.index());
        const auto* const ret = file.find(name, kind);
        EXPECT_NE(ret, nullptr) << file.whyMissing(name, kind);
        return ret;
    }
    /// The facts and the data of a part
    template <typename Info>
    [[nodiscard]] const Info& info(std::string_view name = "") const {
        const auto* const found = part<Info>(name);
        static const Info NOTHING{};
        return found != nullptr ? std::get<Info>(found->info) : NOTHING;
    }
    template <typename Info>
    [[nodiscard]] auto data(std::string_view name = "") const {
        const auto* const found = part<Info>(name);
        return info<Info>(name).data(found != nullptr ? file.data(*found) : std::span<const u8>{});
    }
};
