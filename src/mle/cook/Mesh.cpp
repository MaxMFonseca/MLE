#include "Mesh.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>

#include "Builder.h"
#include "Texture.h"

namespace mle::cook {
namespace {
struct Corner {
    vec3f position{0.0F};
    vec3f normal{0.0F};
    vec4f tangent{0.0F};  // w is the side of the bitangent, or 0 when there is no tangent.
    vec2f uv{0.0F};
    vec4f color{1.0F};
    MeshInfo::Skin skin{};
};

/// A corner as it is in the file. Those that are the same become one vertex.
struct Vertex {
    vec3f position;
    MeshInfo::Attributes attributes;
    MeshInfo::Skin skin;
};
static_assert(sizeof(Vertex) == 40);

/// Triangles with the same material
struct Group {
    u32 material = NONE;
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
};

vec3f normalizedOr(vec3f v, vec3f other) {
    const f32 length = glm::length(v);
    return length > 0.0F && length < inf<f32>() ? v / length : other;
}

/// Where a mesh is in the model
class Placement final {
  public:
    explicit Placement(const mat4f& m) :
        m_(m),
        mirrored_(glm::determinant(mat3f{m}) < 0.0F) {
        const mat3f a{m};
        normals_ = mat3f{glm::cross(a[1], a[2]), glm::cross(a[2], a[0]), glm::cross(a[0], a[1])} * (mirrored_ ? -1.0F : 1.0F);
    }
    /// The skeleton puts everything in its place, so the vertices stay where they are.
    explicit Placement(const Skeleton& skeleton) :
        Placement(mat4f{1.0F}) {
        const auto& rows = skeleton.poses.front()[skeleton.joint_of[0]];
        const mat3f m{vec3f{rows[0]}, vec3f{rows[1]}, vec3f{rows[2]}};
        mirrored_ = glm::determinant(m) < 0.0F;
        scale_ = glm::length(m[0]);
    }

    void move(Corner& corner) const {
        const auto position = m_ * vec4f{corner.position, 1.0F};
        corner.position = {sane(position.x), sane(position.y), sane(position.z)};
        corner.normal = normals_ * corner.normal;
        corner.tangent = {mat3f{m_} * vec3f{corner.tangent}, mirrored_ ? -corner.tangent.w : corner.tangent.w};
    }
    /// Then the front of a triangle is its back.
    [[nodiscard]] bool isMirrored() const { return mirrored_; }
    /// How much larger the model is than the vertices say
    [[nodiscard]] f32 scale() const { return scale_; }

  private:
    mat4f m_;
    mat3f normals_{1.0F};
    bool mirrored_;
    f32 scale_ = 1.0F;
};

const cgltf_accessor* find(const cgltf_primitive& primitive, cgltf_attribute_type type, int index = 0) {
    return cgltf_find_accessor(&primitive, type, index);
}

/// How a texture lies on a mesh: which coordinates it takes, and what happens to them
struct UvPlace {
    int set = 0;
    vec2f scale{1.0F};
    f32 rotation = 0.0F;
    vec2f offset{0.0F};

    explicit UvPlace(const cgltf_texture_view& view) :
        set(view.texcoord) {
        if (const auto& t = view.transform; view.has_transform != 0) {
            set = t.has_texcoord != 0 ? t.texcoord : set;
            scale = {t.scale[0], t.scale[1]};
            rotation = t.rotation;
            offset = {t.offset[0], t.offset[1]};
        }
    }
    bool operator==(const UvPlace&) const = default;
};

/// Of all textures of a material. A mesh has only one set of coordinates, and it is for the first one of these.
std::vector<UvPlace> uvPlacesOf(const cgltf_material& material) {
    const auto& pbr = material.pbr_metallic_roughness;
    std::vector<UvPlace> ret;
    for (const auto* const view :
         {&pbr.base_color_texture, &material.normal_texture, &pbr.metallic_roughness_texture, &material.occlusion_texture, &material.emissive_texture}) {
        if (view->texture != nullptr) {
            ret.emplace_back(*view);
        }
    }
    return ret;
}

void readUvs(const cgltf_primitive& primitive, std::vector<Corner>& corners) {
    auto places = primitive.material != nullptr ? uvPlacesOf(*primitive.material) : std::vector<UvPlace>{};
    places.emplace_back(cgltf_texture_view{});  // When there is no texture
    const auto& place = places.front();
    const auto uvs = Gltf::values<vec2f>(find(primitive, cgltf_attribute_type_texcoord, place.set));
    const auto [sine, cosine] = sinCos(as<f64>(place.rotation) * 180.0 / glm::pi<f64>());
    const mat2f turn{cosine, -sine, sine, cosine};
    for (usize i = 0; i < std::min(uvs.size(), corners.size()); ++i) {
        const vec2f uv = (turn * (uvs[i] * place.scale)) + place.offset;
        corners[i].uv = {sane(uv.x), sane(uv.y)};
    }
}

/// The four strongest joints of each vertex. Weights that a file does not have count for the first joint.
std::expected<void, std::string> readSkin(const cgltf_primitive& primitive, const Skeleton& skeleton, std::vector<Corner>& corners) {
    constexpr usize MAX_SETS = 4;  // Of four joints each. All of them may be the same values, so a small file could ask for thousands.
    std::vector<std::vector<vec4f>> joints;
    std::vector<std::vector<vec4f>> weights;
    while (joints.size() < MAX_SETS) {
        const int set = as<int>(joints.size());
        auto j = Gltf::values<vec4f>(find(primitive, cgltf_attribute_type_joints, set));
        auto w = Gltf::values<vec4f>(find(primitive, cgltf_attribute_type_weights, set));
        if (j.size() != corners.size() || w.size() != corners.size()) {
            break;
        }
        joints.push_back(std::move(j));
        weights.push_back(std::move(w));
    }
    std::vector<std::pair<f32, u8>> influences;
    for (usize i = 0; i < corners.size(); ++i) {
        influences.assign(1, {1e-12F, skeleton.joint_of[0]});
        for (usize set = 0; set < joints.size(); ++set) {
            for (glm::length_t k = 0; k < 4; ++k) {
                const f32 weight = weights[set][i][k];
                const auto joint = as<usize>(std::max(joints[set][i][k], 0.0F));
                if (weight > 0.0F && joint >= skeleton.joint_of.size()) {
                    return std::unexpected(fmt::format("a vertex needs joint {}, but its skeleton has only {}", joint, skeleton.joint_of.size()));
                }
                if (weight > 0.0F) {
                    influences.emplace_back(weight, skeleton.joint_of[joint]);
                }
            }
        }
        std::ranges::sort(influences, [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        influences.resize(std::min<usize>(influences.size(), 4));
        const f32 sum = std::accumulate(influences.begin(), influences.end(), 0.0F, [](f32 s, const auto& influence) { return s + influence.first; });
        auto& skin = corners[i].skin;
        int rest = 255;
        for (usize k = 0; k < influences.size(); ++k) {
            const auto [weight, joint] = influences[k];
            const auto number = as<u8>((weight / sum * 255.0F) + 0.5F);
            const auto at = as<glm::length_t>(k);
            skin.weights[at] = number;
            skin.joints[at] = number > 0 ? joint : u8{0};
            rest -= number;
        }
        skin.weights[0] = as<u8>(skin.weights[0] + rest);  // What was lost by rounding
    }
    return {};
}

/// Three indices for each triangle. Nothing for points and lines.
std::vector<u32> readTriangles(const cgltf_primitive& primitive, usize vertices) {
    std::vector<u32> list;
    if (primitive.indices != nullptr) {
        list = Gltf::indices(*primitive.indices);
    } else {
        list.resize(vertices);
        std::iota(list.begin(), list.end(), 0U);
    }
    std::vector<u32> ret;
    switch (primitive.type) {
        case cgltf_primitive_type_triangles:
            list.resize(list.size() / 3 * 3);
            return list;
        case cgltf_primitive_type_triangle_strip:
            for (usize i = 2; i < list.size(); ++i) {
                ret.insert(ret.end(), {list[i - 2], list[i - 1 + (i % 2)], list[i - (i % 2)]});
            }
            return ret;
        case cgltf_primitive_type_triangle_fan:
            for (usize i = 2; i < list.size(); ++i) {
                ret.insert(ret.end(), {list[i - 1], list[i], list[0]});
            }
            return ret;
        default:
            return {};
    }
}

/// Gives each triangle corners of its own.
void separate(std::vector<Corner>& corners, std::vector<u32>& indices) {
    std::vector<Corner> ret;
    ret.reserve(indices.size());
    std::ranges::transform(indices, std::back_inserter(ret), [&](u32 i) { return corners[i]; });
    corners = std::move(ret);
    std::iota(indices.begin(), indices.end(), 0U);
}

/// The normals of the triangles, as glTF wants it for a mesh without normals.
void addNormals(std::vector<Corner>& corners, std::vector<u32>& indices) {
    separate(corners, indices);
    for (usize i = 0; i < corners.size(); i += 3) {
        const auto normal = glm::cross(corners[i + 1].position - corners[i].position, corners[i + 2].position - corners[i].position);
        for (usize k = i; k < i + 3; ++k) {
            corners[k].normal = normal;
            corners[k].tangent = vec4f{0.0F};
        }
    }
}

/// The same tangents that a program had when it made a normal map.
void addTangents(std::vector<Corner>& corners, std::vector<u32>& indices) {
    std::vector<vec4f> tangents(indices.size());
    std::ranges::for_each(corners, [](Corner& corner) { corner.normal = normalizedOr(corner.normal, {0.0F, 1.0F, 0.0F}); });
    meshopt_generateTangents(&tangents[0].x, indices.data(), indices.size(), &corners[0].position.x, corners.size(), sizeof(Corner), &corners[0].normal.x,
                             sizeof(Corner), &corners[0].uv.x, sizeof(Corner), meshopt_TangentCompatible);
    separate(corners, indices);
    for (usize i = 0; i < corners.size(); ++i) {
        corners[i].tangent = {vec3f{tangents[i]}, -tangents[i].w};  // In glTF, v points down and the y of a normal map up.
    }
}

Vertex pack(const Corner& corner) {
    const auto normal = normalizedOr(corner.normal, {0.0F, 1.0F, 0.0F});
    // Whoever gives the mesh another material may need a tangent, so there is always one that works.
    const auto any = glm::cross(normal, std::abs(normal.x) < 0.7F ? vec3f{1.0F, 0.0F, 0.0F} : vec3f{0.0F, 1.0F, 0.0F});
    auto tangent = packDirection(normalizedOr(vec3f{corner.tangent}, glm::normalize(any)));
    tangent.y = as<i16>((as<u32>(tangent.y) & ~1U) | (corner.tangent.w < 0.0F ? 1U : 0U));
    const vec4f color = glm::clamp(corner.color, 0.0F, 1.0F);
    return {
        .position = corner.position + 0.0F,  // This makes -0 to 0, so that equal vertices have equal bytes.
        .attributes = {.normal = packDirection(normal),
                       .tangent = tangent,
                       .uv = corner.uv + 0.0F,
                       .color = {toSrgb(color.r), toSrgb(color.g), toSrgb(color.b), as<u8>((color.a * 255.0F) + 0.5F)}},
        .skin = corner.skin,
    };
}

std::expected<void, std::string> readPrimitive(const cgltf_primitive& primitive, const Placement& placement, const Skeleton* skeleton, Group& out) {
    const auto positions = Gltf::values<vec3f>(find(primitive, cgltf_attribute_type_position));
    auto indices = readTriangles(primitive, positions.size());
    if (positions.empty() || indices.empty()) {
        return {};
    }
    if (std::ranges::max(indices) >= positions.size()) {
        return std::unexpected("a triangle needs a vertex that does not exist");
    }
    std::vector<Corner> corners(positions.size());
    const auto normals = Gltf::values<vec3f>(find(primitive, cgltf_attribute_type_normal));
    const auto tangents = Gltf::values<vec4f>(find(primitive, cgltf_attribute_type_tangent));
    const auto* const color = find(primitive, cgltf_attribute_type_color);
    const auto colors = Gltf::values<vec4f>(color);
    const auto opaque_colors = Gltf::values<vec3f>(color);
    for (usize i = 0; i < corners.size(); ++i) {
        corners[i].position = positions[i];
        corners[i].normal = i < normals.size() ? normals[i] : vec3f{0.0F};
        corners[i].tangent = i < tangents.size() ? tangents[i] : vec4f{0.0F};
        corners[i].color = i < colors.size() ? colors[i] : i < opaque_colors.size() ? vec4f{opaque_colors[i], 1.0F} : vec4f{1.0F};
    }
    readUvs(primitive, corners);
    if (skeleton != nullptr) {
        if (const auto skin_r = readSkin(primitive, *skeleton, corners); !skin_r) {
            return skin_r;
        }
    }

    if (normals.empty()) {
        addNormals(corners, indices);  // While the front of a triangle is still where the file says
    } else if (corners.size() > indices.size()) {
        separate(corners, indices);  // Many primitives may share one list of vertices. Each one keeps only what it uses.
    }
    std::ranges::for_each(corners, [&](Corner& corner) { placement.move(corner); });
    for (usize i = 0; placement.isMirrored() && i < indices.size(); i += 3) {
        std::swap(indices[i + 1], indices[i + 2]);
    }
    const bool has_normal_map = primitive.material != nullptr && primitive.material->normal_texture.texture != nullptr;
    if (has_normal_map && (tangents.empty() || normals.empty())) {
        addTangents(corners, indices);
    }

    const auto first = as<u32>(out.vertices.size());
    std::ranges::transform(corners, std::back_inserter(out.vertices), pack);
    std::ranges::transform(indices, std::back_inserter(out.indices), [&](u32 i) { return first + i; });
    return {};
}

/// Makes equal vertices one, and removes triangles without an area.
void weld(Group& group) {
    std::vector<u32> remap(group.vertices.size());
    const usize count =
        meshopt_generateVertexRemap(remap.data(), group.indices.data(), group.indices.size(), group.vertices.data(), group.vertices.size(), sizeof(Vertex));
    std::vector<Vertex> vertices(count);
    meshopt_remapVertexBuffer(vertices.data(), group.vertices.data(), group.vertices.size(), sizeof(Vertex), remap.data());
    meshopt_remapIndexBuffer(group.indices.data(), group.indices.data(), group.indices.size(), remap.data());
    group.vertices = std::move(vertices);
    usize end = 0;
    for (usize i = 0; i < group.indices.size(); i += 3) {
        const auto at = [&](usize k) { return group.vertices[group.indices[i + k]].position; };
        if (at(0) != at(1) && at(1) != at(2) && at(2) != at(0)) {
            std::copy_n(group.indices.begin() + as<isize>(i), 3, group.indices.begin() + as<isize>(end));
            end += 3;
        }
    }
    group.indices.resize(end);
}

/// An index has 16 bits, so a group with more vertices becomes several. What they share is in both.
std::vector<Group> split(Group group) {
    constexpr usize MAX_VERTICES = max<u16>();
    std::vector<Group> ret;
    if (group.vertices.size() <= MAX_VERTICES) {
        ret.push_back(std::move(group));
        return ret;
    }
    std::vector<u32> sorted(group.indices.size());
    meshopt_spatialSortTriangles(sorted.data(), group.indices.data(), sorted.size(), &group.vertices[0].position.x, group.vertices.size(), sizeof(Vertex));
    std::vector<u32> number_of(group.vertices.size(), NONE);
    std::vector<u32> used;
    for (usize i = 0; i < sorted.size(); i += 3) {
        if (ret.empty() || ret.back().vertices.size() + 3 > MAX_VERTICES) {
            ret.push_back({.material = group.material, .vertices = {}, .indices = {}});
            std::ranges::for_each(used, [&](u32 v) { number_of[v] = NONE; });
            used.clear();
        }
        for (usize k = i; k < i + 3; ++k) {
            auto& number = number_of[sorted[k]];
            if (number == NONE) {
                number = as<u32>(ret.back().vertices.size());
                ret.back().vertices.push_back(group.vertices[sorted[k]]);
                used.push_back(sorted[k]);
            }
            ret.back().indices.push_back(number);
        }
    }
    return ret;
}

struct Lod {
    std::vector<u32> indices;
    f32 error = 0.0F;
};

/// All groups of a mesh in one list, so that a border between two of them changes on both sides in the same way.
struct Whole {
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    std::vector<usize> begins;  // Of the vertices of each group

    explicit Whole(const std::vector<Group>& groups) {
        for (const auto& group : groups) {
            const auto begin = as<u32>(vertices.size());
            begins.push_back(begin);
            std::ranges::copy(group.vertices, std::back_inserter(vertices));
            std::ranges::transform(group.indices, std::back_inserter(indices), [&](u32 i) { return begin + i; });
        }
    }
    /// Sorts triangles by group. The vertices have the numbers that they have there.
    [[nodiscard]] std::vector<std::vector<u32>> divide(std::span<const u32> triangles) const {
        std::vector<std::vector<u32>> ret(begins.size());
        const auto group_of = [&](u32 v) { return as<usize>(std::ranges::upper_bound(begins, v) - begins.begin()) - 1; };
        for (usize i = 0; i < triangles.size(); i += 3) {
            const auto triangle = triangles.subspan(i, 3);
            const usize group = group_of(triangle[0]);
            // The simplifier keeps the borders between groups, so every triangle is in one of them. Another one would write behind the end of a list.
            if (std::ranges::all_of(triangle, [&](u32 v) { return group_of(v) == group; })) {
                std::ranges::transform(triangle, std::back_inserter(ret[group]), [&](u32 v) { return as<u32>(v - begins[group]); });
            }
        }
        return ret;
    }
};

/// What the simplifier knows about a vertex besides its position
struct Look {
    vec3f normal;
    vec3f color;
    vec2f uv;
};

class Simplifier final {
  public:
    explicit Simplifier(const Whole& mesh) :
        mesh_(mesh),
        locks_(mesh.vertices.size()) {
        for (const auto& vertex : mesh.vertices) {
            const auto& a = vertex.attributes;
            looks_.push_back({.normal = unpackDirection(a.normal), .color = vec3f{a.color} / 255.0F, .uv = a.uv});
        }
        // How much a wrong place in the picture counts depends on how large the picture is on the mesh.
        f32 uv_area = 0.0F;
        for (usize i = 0; i < mesh.indices.size(); i += 3) {
            const auto uv = [&](usize k) { return looks_[mesh.indices[i + k]].uv; };
            uv_area += std::abs(glm::determinant(mat2f{uv(1) - uv(0), uv(2) - uv(0)})) * 0.5F;
        }
        weights_[6] = weights_[7] = uv_area > 0.0F ? 1.0F / std::sqrt(uv_area / as<f32>(mesh.indices.size() / 3)) : 0.0F;

        // Seams inside of a group may open where nobody sees it, but not between two groups: they would get triangles of each other.
        std::vector<u32> same_place(mesh.vertices.size());
        meshopt_generatePositionRemap(same_place.data(), &mesh.vertices[0].position.x, mesh.vertices.size(), sizeof(Vertex));
        for (usize group = 0; group < mesh.begins.size(); ++group) {
            const usize end = group + 1 < mesh.begins.size() ? mesh.begins[group + 1] : mesh.vertices.size();
            for (usize i = mesh.begins[group]; i < end; ++i) {
                if (same_place[i] < mesh.begins[group]) {
                    locks_[i] = locks_[same_place[i]] = meshopt_SimplifyVertex_Protect;
                }
            }
        }
    }

    [[nodiscard]] Lod run(const Lod& from, usize triangles) const {
        // Most models have a seam at every second vertex, and without PERMISSIVE nothing could be done about those.
        constexpr u32 OPTIONS =
            u32{meshopt_SimplifyPermissive} | u32{meshopt_SimplifyPrune} | u32{meshopt_SimplifyErrorAbsolute} | u32{meshopt_SimplifyErrorClamped};
        Lod ret{.indices = std::vector<u32>(from.indices.size())};
        ret.indices.resize(meshopt_simplifyWithAttributes(ret.indices.data(), from.indices.data(), from.indices.size(), &mesh_.vertices[0].position.x,
                                                          mesh_.vertices.size(), sizeof(Vertex), &looks_[0].normal.x, sizeof(Look), weights_.data(),
                                                          weights_.size(), locks_.data(), triangles * 3, max<f32>(), OPTIONS, &ret.error));
        ret.error += from.error;
        return ret;
    }

  private:
    const Whole& mesh_;
    std::vector<Look> looks_;
    std::vector<u8> locks_;
    std::array<f32, 8> weights_{0.5F, 0.5F, 0.5F, 1.0F, 1.0F, 1.0F, 0.0F, 0.0F};  // Of the numbers in Look
};

std::vector<Lod> makeLods(const Whole& mesh, const Options& options) {
    constexpr usize MIN_TRIANGLES = 100;  // Fewer cost the same.
    constexpr f32 MAX_KEPT = 0.8F;        // A level that is not much smaller than the one before is not worth its memory.
    const Simplifier simplifier{mesh};
    std::vector<Lod> ret{{.indices = mesh.indices}};
    if (mesh.indices.size() / 3 > options.triangles) {
        // It removes small parts, and nothing would be left of a mesh that has no other ones.
        if (auto limited = simplifier.run(ret[0], options.triangles); !limited.indices.empty()) {
            ret[0] = std::move(limited);
        }
    }
    while (ret.size() < options.lods && ret.back().indices.size() / 6 >= MIN_TRIANGLES) {
        auto next = simplifier.run(ret.back(), ret.back().indices.size() / 6);
        if (as<f32>(next.indices.size()) > as<f32>(ret.back().indices.size()) * MAX_KEPT || next.indices.empty()) {
            break;
        }
        ret.push_back(std::move(next));
    }
    return ret;
}

/// Calls fn with the place of every vertex in every pose.
template <typename Fn>
void forEachPlace(std::span<const Vertex> vertices, const Skeleton* skeleton, const Fn& fn) {
    if (skeleton == nullptr) {
        std::ranges::for_each(vertices, fn, &Vertex::position);
        return;
    }
    for (const auto& pose : skeleton->poses) {
        for (const auto& vertex : vertices) {
            const vec4f p{vertex.position, 1.0F};
            vec3f place{0.0F};
            for (glm::length_t i = 0; i < 4 && vertex.skin.weights[i] > 0; ++i) {
                const auto& m = pose[vertex.skin.joints[i]];
                place += vec3f{glm::dot(m[0], p), glm::dot(m[1], p), glm::dot(m[2], p)} * (as<f32>(vertex.skin.weights[i]) / 255.0F);
            }
            fn(place);
        }
    }
}

void addBounds(std::span<const Vertex> vertices, const Skeleton* skeleton, MeshInfo& info) {
    info.box = AABB::empty();
    forEachPlace(vertices, skeleton, [&](vec3f place) { info.box.expand(place); });
    f32 radius2 = 0.0F;
    const auto center = info.box.center();
    forEachPlace(vertices, skeleton, [&](vec3f place) { radius2 = std::max(radius2, glm::distance2(place, center)); });
    info.sphere = Sphere{center, std::sqrt(radius2)};
    info.unposed = AABB::empty();
    std::ranges::for_each(vertices, [&](vec3f position) { info.unposed.expand(position); }, &Vertex::position);
}

/// The triangles of a mesh, sorted by material
std::expected<std::vector<Group>, std::string> readGroups(const Gltf& gltf, const cgltf_node& node, const Placement& placement, const Skeleton* skeleton,
                                                          std::span<const u32> materials) {
    std::vector<Group> groups;
    for (const auto& primitive : std::span{node.mesh->primitives, node.mesh->primitives_count}) {
        const u32 material = primitive.material != nullptr ? materials[cgltf_material_index(gltf.get(), primitive.material)] : NONE;
        auto group = std::ranges::find(groups, material, &Group::material);
        if (group == groups.end()) {
            group = groups.insert(group, {.material = material, .vertices = {}, .indices = {}});
        }
        if (const auto read_r = readPrimitive(primitive, placement, skeleton, *group); !read_r) {
            return std::unexpected(read_r.error());
        }
    }
    std::vector<Group> ret;
    for (auto& group : groups) {
        if (!group.indices.empty()) {
            weld(group);
            std::ranges::move(split(std::move(group)), std::back_inserter(ret));
        }
    }
    return ret;
}

/// What goes into the file, in an order that is fast for the graphics card
struct Arranged {
    std::vector<MeshInfo::Submesh> submeshes;
    std::vector<Vertex> vertices;
    std::vector<u16> indices;

    void add(const Group& group, std::vector<std::vector<u32>> lods) {
        MeshInfo::Submesh submesh{.material = group.material, .first_vertex = as<u32>(vertices.size()), .lods = std::vector<MeshInfo::Lod>(lods.size())};
        std::vector<u32> number_of(group.vertices.size(), NONE);
        // The coarse ones first, so that their vertices are close to each other in memory.
        for (usize i = lods.size(); i-- > 0;) {
            auto& own = lods[i];
            submesh.lods[i] = {.first_index = as<u32>(indices.size()), .indices = as<u32>(own.size())};
            if (own.empty()) {
                continue;
            }
            constexpr f32 MORE_VERTICES = 1.05F;  // As much is fine when fewer pixels are drawn twice.
            meshopt_optimizeVertexCache(own.data(), own.data(), own.size(), group.vertices.size());
            meshopt_optimizeOverdraw(own.data(), own.data(), own.size(), &group.vertices[0].position.x, group.vertices.size(), sizeof(Vertex), MORE_VERTICES);
            for (const u32 v : own) {
                if (number_of[v] == NONE) {
                    number_of[v] = submesh.vertices++;
                    vertices.push_back(group.vertices[v]);
                }
                indices.push_back(as<u16>(number_of[v]));
            }
        }
        if (submesh.vertices > 0) {
            submeshes.push_back(std::move(submesh));
        }
    }
};
}  // namespace

Amount amountOf(const cgltf_mesh& mesh) {
    Amount ret;
    for (const auto& primitive : std::span{mesh.primitives, mesh.primitives_count}) {
        const auto* const positions = find(primitive, cgltf_attribute_type_position);
        const usize vertices = positions != nullptr ? positions->count : 0;
        ret.vertices += vertices;
        const usize indices = primitive.indices != nullptr ? primitive.indices->count : vertices;
        const bool is_list = primitive.type != cgltf_primitive_type_triangle_strip && primitive.type != cgltf_primitive_type_triangle_fan;
        ret.corners += is_list ? indices : std::max<usize>(indices, 2) * 3 - 6;
    }
    return ret;
}

bool needsMoreUvs(const cgltf_material& material) {
    const auto places = uvPlacesOf(material);
    return std::ranges::any_of(places, [&](const UvPlace& place) { return place != places.front(); });
}

std::expected<std::optional<std::pair<MeshInfo, Bytes>>, std::string> cookMesh(const Gltf& gltf, const cgltf_node& node, const Skeleton* skeleton,
                                                                               std::span<const u32> materials, const Options& options, usize max_moved) {
    const auto placement = skeleton != nullptr ? Placement{*skeleton} : Placement{gltf.toModel(node)};
    const auto groups_r = readGroups(gltf, node, placement, skeleton, materials);
    if (!groups_r) {
        return std::unexpected(groups_r.error());
    }
    const Whole whole{*groups_r};
    if (whole.indices.empty()) {
        return std::nullopt;
    }

    MeshInfo info{.skeleton = skeleton != nullptr ? skeleton->part : NONE};
    std::vector<std::vector<std::vector<u32>>> of_groups(groups_r->size());
    for (const auto& lod : makeLods(whole, options)) {
        info.errors.push_back(lod.error * placement.scale());
        auto divided = whole.divide(lod.indices);
        for (usize i = 0; i < divided.size(); ++i) {
            of_groups[i].push_back(std::move(divided[i]));
        }
    }
    Arranged arranged;
    for (usize i = 0; i < of_groups.size(); ++i) {
        arranged.add((*groups_r)[i], std::move(of_groups[i]));
    }
    info.vertices = as<u32>(arranged.vertices.size());
    info.indices = as<u32>(arranged.indices.size());
    info.submeshes = std::move(arranged.submeshes);
    if (const usize poses = skeleton != nullptr ? skeleton->poses.size() : 1; info.vertices > max_moved / poses) {
        return std::unexpected(
            fmt::format("{} vertices in {} poses are too many, together with the meshes before it. Shorter clips help, or a limit for its triangles",
                        info.vertices, poses));
    }
    addBounds(arranged.vertices, skeleton, info);
    if (!std::isfinite(info.sphere.radius())) {
        return std::unexpected("a clip makes it infinitely large");
    }

    Bytes data;
    const auto append_all = [&]<typename T>(T Vertex::* member) {
        std::vector<T> values;
        std::ranges::transform(arranged.vertices, std::back_inserter(values), member);
        append(data, values);
    };
    append_all(&Vertex::position);
    append_all(&Vertex::attributes);
    if (skeleton != nullptr) {
        append_all(&Vertex::skin);
    }
    append(data, arranged.indices);
    return std::pair{std::move(info), std::move(data)};
}
}  // namespace mle::cook
