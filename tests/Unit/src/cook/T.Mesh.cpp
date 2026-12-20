#include <cmath>
#include <functional>
#include <numbers>
#include <numeric>

#include "Glb.h"
#include "World.h"
#include "mle/utils/Hash.h"

namespace {
using cook::MeshInfo;

struct Corner {
    vec3f position{0.0F};
    vec3f normal{0.0F, 0.0F, 1.0F};
    vec2f uv{0.0F};
    vec3f tangent{0.0F};
    vec3f bitangent{0.0F};
    vec4u8 color{255};
};
using Triangle = std::array<Corner, 3>;

/// In the axes of the file
std::vector<Triangle> trianglesOf(const Cooked& cooked, usize lod = 0, u32 material = cook::NONE) {
    const auto& info = cooked.info<MeshInfo>();
    const auto data = cooked.data<MeshInfo>();
    std::vector<Triangle> ret;
    for (const auto& submesh : info.submeshes) {
        if (material != cook::NONE && submesh.material != material) {
            continue;
        }
        const auto indices = data.indices.subspan(submesh.lods[lod].first_index, submesh.lods[lod].indices);
        for (usize i = 0; i < indices.size(); i += 3) {
            auto& triangle = ret.emplace_back();
            for (usize k = 0; k < 3; ++k) {
                const auto& a = data.attributes[submesh.first_vertex + indices[i + k]];
                auto& corner = triangle.at(k);
                corner = {.position = inFile(data.positions[submesh.first_vertex + indices[i + k]]),
                          .normal = inFile(cook::unpackDirection(a.normal)),
                          .uv = a.uv,
                          .tangent = inFile(cook::unpackDirection(a.tangent)),
                          .color = a.color};
                corner.bitangent = glm::cross(corner.normal, corner.tangent) * (a.tangent.y % 2 != 0 ? -1.0F : 1.0F);
            }
        }
    }
    return ret;
}

/// The same triangles in any order, each with the same front
void expectSame(const std::vector<Triangle>& actual, const std::vector<Triangle>& expected) {
    const auto same = [](const Corner& a, const Corner& b) {
        return glm::distance(a.position, b.position) < 1e-5F && glm::distance(a.normal, b.normal) < 1e-3F && glm::distance(a.uv, b.uv) < 1e-5F;
    };
    ASSERT_EQ(actual.size(), expected.size());
    for (const auto& e : expected) {
        const bool is_there = std::ranges::any_of(actual, [&](const Triangle& a) {
            return (same(a[0], e[0]) && same(a[1], e[1]) && same(a[2], e[2])) || (same(a[1], e[0]) && same(a[2], e[1]) && same(a[0], e[2])) ||
                   (same(a[2], e[0]) && same(a[0], e[1]) && same(a[1], e[2]));
        });
        EXPECT_TRUE(is_there) << "no triangle at " << fmt::format("{} {} {}", e[0].position, e[1].position, e[2].position);
    }
}

/// A surface as a file has it. at() gives the corner for two numbers from 0 to 1.
struct Surface {
    std::vector<Corner> corners;
    std::vector<u32> indices;

    Surface() = default;
    Surface(u32 columns, u32 rows, const std::function<Corner(f32, f32)>& at) {
        for (u32 y = 0; y <= rows; ++y) {
            for (u32 x = 0; x <= columns; ++x) {
                corners.push_back(at(as<f32>(x) / as<f32>(columns), as<f32>(y) / as<f32>(rows)));
                if (const u32 i = as<u32>(corners.size()) - 1; x < columns && y < rows) {
                    indices.insert(indices.end(), {i, i + 1, i + columns + 1, i + 1, i + columns + 2, i + columns + 1});
                }
            }
        }
    }

    /// Everything a mesh needs, as attributes for Glb::primitive()
    std::vector<std::pair<std::string, int>> addTo(Glb& glb) const {
        const auto add = [&]<typename T>(T Corner::* member) {
            std::vector<T> values;
            std::ranges::transform(corners, std::back_inserter(values), member);
            return glb.addValues(values);
        };
        return {{"POSITION", add(&Corner::position)}, {"NORMAL", add(&Corner::normal)}, {"TEXCOORD_0", add(&Corner::uv)}};
    }
    [[nodiscard]] std::vector<Triangle> triangles() const {
        std::vector<Triangle> ret;
        for (usize i = 0; i < indices.size(); i += 3) {
            ret.push_back({corners[indices[i]], corners[indices[i + 1]], corners[indices[i + 2]]});
        }
        return ret;
    }
};

Surface waves() {
    return {6, 5, [](f32 u, f32 v) {
                return Corner{.position = {u, v, 0.1F * std::sin(5.0F * u)},
                              .normal = glm::normalize(vec3f{-0.5F * std::cos(5.0F * u), 0.0F, 1.0F}),
                              .uv = {u, 1.0F - v}};
            }};
}

/// A ring with a radius of 1 and a thickness of 0.8. It has no border, but its texture has a seam.
Surface ring(u32 columns, u32 rows, f32 begin = 0.0F, f32 end = 1.0F) {
    return {columns, rows, [&](f32 u, f32 v) {
                // The last ones are the first ones again, not almost.
                const auto angle = [](f32 part) { return as<f32>(std::remainder(part, 1.0) * 2.0 * std::numbers::pi); };
                const f32 a = angle(begin + (u * (end - begin)));
                const f32 b = angle(v);
                const vec3f out{std::cos(a), std::sin(a), 0.0F};
                const vec3f normal = (out * std::cos(b)) + vec3f{0.0F, 0.0F, std::sin(b)};
                return Corner{.position = out + (normal * 0.4F), .normal = normal, .uv = {u, v}};
            }};
}

/// Whether there is a triangle on the other side of every edge
bool isClosed(const std::vector<Triangle>& triangles) {
    const auto hash = []<typename T>(const T& v) { return hash64({rAs<const u8*>(&v), sizeof(T)}); };
    u64 sum = 0;  // Every edge adds a number, and takes it away again in the other direction.
    for (const auto& triangle : triangles) {
        for (usize k = 0; k < 3; ++k) {
            const std::array edge{hash(triangle.at(k).position), hash(triangle.at((k + 1) % 3).position)};
            sum += edge[0] < edge[1] ? hash(edge) : u64{0} - hash(std::array{edge[1], edge[0]});
        }
    }
    return sum == 0;
}

std::string text(const mat4f& m) {
    return fmt::format("[{}]", fmt::join(std::span{&m[0][0], 16}, ","));
}
}  // namespace

TEST(CookMesh, IsWhereItsNodesPutIt) {
    const auto parent = glm::translate(mat4f{1.0F}, {1.0F, 2.0F, 3.0F}) * glm::rotate(mat4f{1.0F}, 0.7F, glm::normalize(vec3f{1.0F, 2.0F, 0.0F}));
    const quat turn = glm::angleAxis(-1.1F, vec3f{0.0F, 1.0F, 0.0F});
    for (const vec3f scale : {vec3f{1.0F, 2.0F, 3.0F}, vec3f{-1.0F, 2.0F, 3.0F}, vec3f{-1.0F, 2.0F, -3.0F}, vec3f{-0.5F}}) {
        Glb glb;
        const auto surface = waves();
        glb.addMesh({Glb::primitive(surface.addTo(glb), glb.addValues(surface.indices))});
        glb.addNode(fmt::format(R"("matrix":{},"children":[1])", text(parent)));
        glb.addNode(fmt::format(R"("name":"Waves","mesh":0,"translation":[4,0,0],"rotation":[{},{},{},{}],"scale":[{},{},{}])", turn.x, turn.y, turn.z, turn.w,
                                scale.x, scale.y, scale.z));
        const Cooked cooked{glb};

        const auto to_model = parent * glm::translate(mat4f{1.0F}, {4.0F, 0.0F, 0.0F}) * glm::mat4_cast(turn) * glm::scale(mat4f{1.0F}, scale);
        auto expected = surface.triangles();
        for (auto& triangle : expected) {
            for (auto& corner : triangle) {
                corner.position = vec3f{to_model * vec4f{corner.position, 1.0F}};
                corner.normal = glm::normalize(glm::transpose(glm::inverse(mat3f{to_model})) * corner.normal);
            }
            // In a mirror, the front of a triangle would be its back.
            if (glm::determinant(to_model) < 0.0F) {
                std::swap(triangle[1], triangle[2]);
            }
            EXPECT_GT(glm::dot(glm::cross(triangle[1].position - triangle[0].position, triangle[2].position - triangle[0].position), triangle[0].normal), 0.0F);
        }
        expectSame(trianglesOf(cooked), expected);

        const auto& info = cooked.info<MeshInfo>("Waves");
        EXPECT_EQ(info.vertices, surface.corners.size()) << "Every vertex once";
        auto box = AABB::empty();
        for (const auto& corner : surface.corners) {
            const vec3f p{to_model * vec4f{corner.position, 1.0F}};
            box.expand(p);
            EXPECT_LE(glm::distance(p, inFile(info.sphere.center())), info.sphere.radius() * 1.0001F);
        }
        const auto actual = info.box.transformed(TO_FILE);
        EXPECT_LT(glm::distance(actual.min(), box.min()) + glm::distance(actual.max(), box.max()), 1e-4F);
    }
}

TEST(CookMesh, EveryWayToWriteTrianglesWorks) {
    const auto corner = [](f32 x, f32 y) { return Corner{.position = {x, y, 0.0F}}; };
    Surface ladder;
    ladder.corners = {corner(0, 0), corner(1, 0), corner(0, 1), corner(1, 1), corner(0, 2), corner(1, 2)};
    ladder.indices = {0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4};
    Surface fan;
    fan.corners = {corner(0, 0), corner(2, 0), corner(3, 1), corner(2, 2), corner(0, 2)};
    fan.indices = {1, 2, 0, 2, 3, 0, 3, 4, 0};
    Surface list;
    list.corners = {corner(0, 0), corner(1, 0), corner(0, 1), corner(5, 0), corner(6, 0), corner(5, 1)};
    list.indices = {0, 1, 2, 3, 4, 5};
    for (const auto& [surface, mode] : {std::pair{ladder, 5}, {fan, 6}, {list, 4}}) {
        for (const bool has_indices : {false, true}) {
            Glb glb;
            std::vector<u16> numbers(surface.corners.size());
            std::iota(numbers.begin(), numbers.end(), u16{0});
            glb.addMesh({Glb::primitive(surface.addTo(glb), has_indices ? glb.addValues(numbers) : -1, fmt::format(R"(,"mode":{})", mode))});
            glb.addNode(R"("mesh":0)");
            expectSame(trianglesOf(Cooked{glb}), surface.triangles());
        }
    }
}

TEST(CookMesh, NumbersMayBeIntegers) {
    Glb glb;
    const auto surface = waves();
    auto attributes = surface.addTo(glb);
    std::vector<vec2<u16>> uvs;
    std::ranges::transform(surface.corners, std::back_inserter(uvs), [](const Corner& corner) { return vec2<u16>{(corner.uv * 65'535.0F) + 0.5F}; });
    attributes.back().second = glb.addValues(uvs, R"(,"normalized":true)");
    std::vector<vec4u8> weights(uvs.size(), {155, 100, 0, 0});
    attributes.emplace_back("WEIGHTS_0", glb.addValues(weights, R"(,"normalized":true)"));
    attributes.emplace_back("JOINTS_0", glb.addValues(std::vector<vec4u8>(uvs.size(), {0, 1, 0, 0})));
    glb.addMesh({Glb::primitive(attributes, glb.addValues(surface.indices))});
    glb.addNode(R"("mesh":0,"skin":0)");
    glb.addNode(R"("name":"A","children":[2])");
    glb.addNode(R"("name":"B")");
    glb.add("skins", R"("joints":[1,2])");
    const Cooked cooked{glb};
    for (const auto& a : cooked.data<MeshInfo>().attributes) {
        EXPECT_TRUE(std::ranges::any_of(surface.corners, [&](const Corner& corner) { return glm::distance(corner.uv, a.uv) < 1e-5F; }));
    }
    for (const auto& [joints, of_joints] : cooked.data<MeshInfo>().skin) {
        EXPECT_EQ(joints, vec4u8(1, 2, 0, 0));
        EXPECT_EQ(of_joints, weights[0]);
    }
}

/// What cannot be drawn is no reason to leave out the rest.
TEST(CookMesh, LeavesOutWhatIsNoSurface) {
    Glb glb;
    const auto surface = waves();
    const auto attributes = surface.addTo(glb);
    auto with_empty_ones = surface.indices;
    with_empty_ones.insert(with_empty_ones.end(), {0, 0, 1, 2, 3, 2});
    glb.addMesh({Glb::primitive(attributes, glb.addValues(with_empty_ones)), Glb::primitive(attributes, -1, R"(,"mode":0)"),
                 Glb::primitive(attributes, -1, R"(,"mode":1)")});
    glb.addMesh({Glb::primitive(attributes, -1, R"(,"mode":3)")});
    glb.addNode(R"("mesh":0)");
    glb.addNode(R"("name":"Wire","mesh":1)");
    const Log log;
    const Cooked cooked{glb};
    expectSame(trianglesOf(cooked), surface.triangles());
    EXPECT_EQ(cooked.file.parts().size(), 1U);
    EXPECT_EQ(log.text(), "model.glb: the mesh \"Wire\" has no triangles, so it is left out\n");
}

TEST(CookMesh, IgnoresMorphTargets) {
    Glb glb;
    const auto surface = waves();
    const auto attributes = surface.addTo(glb);
    glb.addMesh({Glb::primitive(attributes, glb.addValues(surface.indices), R"(,"targets":[{"POSITION":1}])")}, R"(,"weights":[0.5])");
    glb.addNode(R"("name":"Face","mesh":0)");
    const Log log;
    expectSame(trianglesOf(Cooked{glb}), surface.triangles());
    EXPECT_EQ(log.text(), "model.glb: the mesh \"Face\" has morph targets, which are left out\n");
}

TEST(CookMesh, WithoutNormalsEveryTriangleIsFlat) {
    Surface roof;
    roof.corners = {{.position = {0, 0, 0}}, {.position = {1, 0, 0}}, {.position = {0, 1, 1}},
                    {.position = {1, 1, 1}}, {.position = {0, 2, 0}}, {.position = {1, 2, 0}}};
    roof.indices = {0, 1, 2, 1, 3, 2, 2, 3, 4, 3, 5, 4};
    Glb glb;
    auto attributes = roof.addTo(glb);
    std::erase_if(attributes, [](const auto& a) { return a.first == "NORMAL"; });
    glb.addMesh({Glb::primitive(attributes, glb.addValues(roof.indices))});
    glb.addNode(R"("mesh":0)");
    auto expected = roof.triangles();
    for (usize i = 0; i < expected.size(); ++i) {
        std::ranges::for_each(expected[i], [&](Corner& corner) { corner.normal = glm::normalize(vec3f{0.0F, i < 2 ? -1.0F : 1.0F, 1.0F}); });
    }
    expectSame(trianglesOf(Cooked{glb}), expected);
}

/// The skeleton turns the triangles around later, together with the normals.
TEST(CookMesh, FlatNormalsOfMirroredSkeletonsPointOut) {
    Glb glb;
    const int positions = glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
    const int joints = glb.addValues(std::vector<vec4<u8>>(3, vec4<u8>{0}));
    const int weights = glb.addValues(std::vector<vec4f>(3, {1, 0, 0, 0}));
    glb.addMesh({Glb::primitive({{"POSITION", positions}, {"JOINTS_0", joints}, {"WEIGHTS_0", weights}})});
    glb.addNode(R"("name":"Hips","scale":[-1,1,1])");
    glb.addNode(R"("mesh":0,"skin":0)");
    glb.add("skins", R"("joints":[0])");
    const Cooked cooked{glb};
    EXPECT_GT(cook::unpackDirection(cooked.data<MeshInfo>().attributes[0].normal).z, 0.99F) << "As in the file, because the joints have not moved it yet";
}

/// Exporters can write one list of vertices for all materials of a mesh.
TEST(CookMesh, PrimitivesMayShareTheirVertices) {
    Glb glb;
    const auto surface = waves();
    const auto attributes = surface.addTo(glb);
    std::vector<std::string> primitives;
    for (usize i = 0; i < surface.indices.size(); i += 3) {
        primitives.push_back(Glb::primitive(attributes, glb.addValues(std::vector<u32>{&surface.indices[i], &surface.indices[i] + 3})));
    }
    glb.addMesh(primitives);
    glb.addNode(R"("mesh":0)");
    const Cooked cooked{glb};
    expectSame(trianglesOf(cooked), surface.triangles());
    EXPECT_EQ(cooked.info<MeshInfo>().vertices, surface.corners.size());
}

/// The normal map of a glTF file has x to the right and y up in the picture, while v goes down.
TEST(CookMesh, TangentsFollowThePicture) {
    const auto flat = [](vec2f begin, vec2f u_axis, vec2f v_axis) {
        return Surface{2, 2, [=](f32 x, f32 y) { return Corner{.position = {x, y, 0.0F}, .uv = begin + (u_axis * x) + (v_axis * y)}; }};
    };
    struct Case {
        Surface surface;
        vec3f tangent;
        vec3f bitangent;
    };
    const std::vector<Case> cases{
        {flat({0, 1}, {1, 0}, {0, -1}), {1, 0, 0}, {0, 1, 0}},    // As it is
        {flat({1, 1}, {-1, 0}, {0, -1}), {-1, 0, 0}, {0, 1, 0}},  // In a mirror
        {flat({0, 0}, {0, 1}, {1, 0}), {0, 1, 0}, {-1, 0, 0}},    // Turned by a quarter
    };
    for (const auto& [surface, tangent, bitangent] : cases) {
        for (const f32 mirror : {1.0F, -1.0F}) {
            Glb glb;
            glb.addPicture(png({1, 1}, {vec4u8{128, 128, 255, 255}}));
            glb.addMaterial(R"("normalTexture":{"index":0})");
            glb.addMesh({Glb::primitive(surface.addTo(glb), glb.addValues(surface.indices), R"(,"material":0)")});
            glb.addNode(fmt::format(R"("mesh":0,"scale":[{},1,1])", mirror));
            for (const auto& triangle : trianglesOf(Cooked{glb})) {
                for (const auto& corner : triangle) {
                    EXPECT_LT(glm::distance(corner.tangent, tangent * vec3f{mirror, 1.0F, 1.0F}), 1e-3F);
                    EXPECT_LT(glm::distance(corner.bitangent, bitangent * vec3f{mirror, 1.0F, 1.0F}), 1e-3F);
                }
            }
        }
    }
}

TEST(CookMesh, KeepsTheTangentsOfTheFile) {
    for (const f32 side : {1.0F, -1.0F}) {
        Glb glb;
        const auto surface = waves();
        auto attributes = surface.addTo(glb);
        std::vector<vec4f> tangents;
        std::ranges::transform(surface.corners, std::back_inserter(tangents),
                               [&](const Corner& c) { return vec4f{glm::normalize(glm::cross(vec3f{1, 0, 0}, c.normal)), side}; });
        attributes.emplace_back("TANGENT", glb.addValues(tangents));
        glb.addMesh({Glb::primitive(attributes, glb.addValues(surface.indices))});
        glb.addNode(R"("mesh":0,"scale":[1,-1,1])");
        for (const auto& triangle : trianglesOf(Cooked{glb})) {
            for (const auto& corner : triangle) {
                const vec3f normal = corner.normal * vec3f{1, -1, 1};
                const vec3f tangent = glm::normalize(glm::cross(vec3f{1, 0, 0}, normal));
                EXPECT_LT(glm::distance(corner.tangent, tangent * vec3f{1, -1, 1}), 1e-3F);
                EXPECT_LT(glm::distance(corner.bitangent, glm::cross(normal, tangent) * side * vec3f{1, -1, 1}), 1e-3F);
            }
        }
    }
}

/// A mesh has one set of texture coordinates, so it gets the one that its material needs, moved as the material says.
TEST(CookMesh, TextureCoordinatesAreThoseOfTheMaterial) {
    const auto surface = waves();
    std::vector<vec2f> others;
    std::ranges::transform(surface.corners, std::back_inserter(others), [](const Corner& c) { return vec2f{c.position} * 3.0F; });
    const auto cook = [&](std::string_view texture) {
        Glb glb;
        glb.addPicture(png({1, 1}, {vec4u8{255}}));
        glb.addMaterial(fmt::format(R"("pbrMetallicRoughness":{{"baseColorTexture":{{"index":0{}}}}},"emissiveTexture":{{"index":0}})", texture));
        auto attributes = surface.addTo(glb);
        attributes.emplace_back("TEXCOORD_1", glb.addValues(others));
        glb.addMesh({Glb::primitive(attributes, glb.addValues(surface.indices), R"(,"material":0)")});
        glb.addNode(R"("mesh":0)");
        return trianglesOf(Cooked{glb});
    };
    const auto expected = [&](const std::function<vec2f(const Corner&)>& uv) {
        auto ret = surface.triangles();
        std::ranges::for_each(ret, [&](Triangle& triangle) { std::ranges::for_each(triangle, [&](Corner& corner) { corner.uv = uv(corner); }); });
        return ret;
    };
    const Log log;
    expectSame(cook(""), surface.triangles());
    EXPECT_EQ(log.text(), "");
    expectSame(cook(R"(,"texCoord":1)"), expected([](const Corner& c) { return vec2f{c.position} * 3.0F; }));
    EXPECT_EQ(log.text(), "model.glb: the textures of the material \"Material\" lie in different ways on a mesh, but MLE has only one for all of them\n");
    // The example in the specification of KHR_texture_transform: first the scale, then a turn against the clock around the upper left corner
    expectSame(cook(R"(,"extensions":{"KHR_texture_transform":{"offset":[0,1],"rotation":1.57079632679,"scale":[0.5,0.5]}})"),
               expected([](const Corner& c) { return vec2f{0.5F * c.uv.y, 1.0F - (0.5F * c.uv.x)}; }));
}

TEST(CookMesh, ColorsAreGammaEncoded) {
    Glb glb;
    const auto surface = waves();
    auto attributes = surface.addTo(glb);
    attributes.emplace_back("COLOR_0", glb.addValues(std::vector<vec4f>(surface.corners.size(), {0.5F, 1.5F, 0.001F, 0.5F})));
    glb.addMesh({Glb::primitive(attributes, glb.addValues(surface.indices))});
    glb.addNode(R"("mesh":0)");
    for (const auto& triangle : trianglesOf(Cooked{glb})) {
        EXPECT_EQ(triangle[0].color, vec4u8(188, 255, 3, 128));
    }
}

TEST(CookMesh, LevelsOfDetailHaveNoHoles) {
    Glb glb;
    std::vector<std::string> primitives;
    for (const bool is_gold : {true, false}) {
        const auto half = is_gold ? ring(100, 80, 0.0F, 0.5F) : ring(100, 80, 0.5F, 1.0F);
        const int material = glb.addMaterial(is_gold ? R"("name":"Gold")" : R"("name":"Iron")");
        primitives.push_back(Glb::primitive(half.addTo(glb), glb.addValues(half.indices), fmt::format(R"(,"material":{})", material)));
    }
    glb.addMesh(primitives);
    glb.addNode(R"("mesh":0)");
    const Cooked cooked{glb};
    const auto& info = cooked.info<MeshInfo>();
    ASSERT_EQ(info.errors.size(), 4U);
    EXPECT_EQ(info.errors[0], 0.0F);
    EXPECT_LT(info.errors[3], 0.2F);
    for (usize lod = 0; lod < info.errors.size(); ++lod) {
        const auto triangles = trianglesOf(cooked, lod);
        EXPECT_TRUE(isClosed(triangles)) << "level " << lod;
        EXPECT_NEAR(as<f32>(triangles.size()) / as<f32>(32'000U >> lod), 1.0F, 0.05F);
        for (const auto& triangle : triangles) {
            const auto middle = (triangle[0].position + triangle[1].position + triangle[2].position) / 3.0F;
            const f32 distance = glm::length(vec2f{glm::length(vec2f{middle}) - 1.0F, middle.z}) - 0.4F;
            EXPECT_LE(std::abs(distance), (1.2F * info.errors[lod]) + 1e-3F);  // The simplifier only estimates its error.
        }
        const auto gold = trianglesOf(cooked, lod, as<u32>(cooked.part<cook::MaterialInfo>("Gold") - cooked.file.parts().data()));
        EXPECT_NEAR(as<f32>(gold.size()) / as<f32>(triangles.size()), 0.5F, 0.05F);
        for (const auto& triangle : gold) {
            EXPECT_TRUE(std::ranges::all_of(triangle, [](const Corner& corner) { return corner.position.y > -1e-5F; })) << "The border has moved";
        }
    }
}

TEST(CookMesh, RulesLimitTheTriangles) {
    Glb glb;
    const auto surface = ring(100, 100);
    glb.addMesh({Glb::primitive(surface.addTo(glb), glb.addValues(surface.indices))});
    glb.addNode(R"("mesh":0)");
    const Sources sources{.files = {{"orc.glb", glb.bytes()}}};
    const auto rules_r = cook::Rules::parse("cook.lua", R"(return { { match = "orc.glb", triangles = 3000, lods = 2 } })");
    const Cooked cooked{sources.cook("orc.glb", *rules_r)};
    const auto& info = cooked.info<MeshInfo>();
    ASSERT_EQ(info.errors.size(), 2U);
    EXPECT_TRUE(info.triangles() <= 3000 && info.triangles() > 2800) << info.triangles();
    EXPECT_GT(info.errors[0], 0.0F);
    EXPECT_GT(info.errors[1], info.errors[0]) << "Both are compared with the original";
}

/// What cannot get any smaller must not disappear.
TEST(CookMesh, ALimitRemovesNoWholeMesh) {
    Glb glb;
    const auto surface = ring(20, 10);
    glb.addMesh({Glb::primitive(surface.addTo(glb), glb.addValues(surface.indices))});
    glb.addNode(R"("name":"Ring","mesh":0)");
    const Sources sources{.files = {{"ring.glb", glb.bytes()}}};
    const Log log;
    const Cooked cooked{sources.cook("ring.glb", *cook::Rules::parse("cook.lua", R"(return { { match = "*", triangles = 1 } })"))};
    EXPECT_EQ(cooked.info<MeshInfo>().triangles(), 400U);
    EXPECT_EQ(log.text(), "ring.glb: the mesh \"Ring\" still has 400 triangles, although 1 are the limit\n");
}

/// An index has 16 bits.
TEST(CookMesh, LargeOnesAreSplit) {
    Glb glb;
    const auto surface = ring(400, 170);
    glb.addMesh({Glb::primitive(surface.addTo(glb), glb.addValues(surface.indices))});
    glb.addNode(R"("mesh":0)");
    const Cooked cooked{glb};
    const auto& info = cooked.info<MeshInfo>();
    EXPECT_EQ(info.submeshes.size(), 2U);
    EXPECT_TRUE(std::ranges::all_of(info.submeshes, [](const auto& submesh) { return submesh.vertices < 65'536; }));
    EXPECT_EQ(info.triangles(), 400U * 170 * 2);
    for (usize lod = 0; lod < info.errors.size(); ++lod) {
        EXPECT_TRUE(isClosed(trianglesOf(cooked, lod))) << "level " << lod;
    }
}

/// A small file can say that the same triangles are there a thousand times.
TEST(CookMesh, MemoryIsLimited) {
    Glb glb;
    const auto surface = waves();
    glb.addMesh(std::vector<std::string>(300, Glb::primitive(surface.addTo(glb), glb.addValues(std::vector<u16>(41'000)))));
    glb.addNode(R"("mesh":0)");
    EXPECT_EQ((Sources{.files = {{"a.glb", glb.bytes()}}}.error("a.glb")),
              "a.glb: all meshes together have too many triangles, only four million are possible");

    // In a strip, every index makes a triangle.
    glb = {};
    const auto strip = Glb::primitive(surface.addTo(glb), glb.addValues(std::vector<u16>(41'000)), R"(,"mode":5)");
    glb.addMesh(std::vector<std::string>(110, strip));
    glb.addNode(R"("mesh":0)");
    EXPECT_EQ((Sources{.files = {{"a.glb", glb.bytes()}}}.error("a.glb")),
              "a.glb: all meshes together have too many triangles, only four million are possible");

    // Or that each of its triangles needs a million vertices.
    glb = {};
    glb.addView(std::string(1'000'000, '\0'));
    const int zeros = glb.add("accessors", R"("componentType":5126,"type":"VEC3","count":1000000)");
    glb.addMesh(std::vector<std::string>(201, Glb::primitive({{"POSITION", zeros}, {"NORMAL", zeros}}, glb.addValues(std::vector<u16>{0, 1, 2}))));
    glb.addNode(R"("mesh":0)");
    EXPECT_EQ((Sources{.files = {{"a.glb", glb.bytes()}}}.error("a.glb")), "a.glb: too many primitives share long lists of vertices");
}
