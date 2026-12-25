#pragma once

#include <expected>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Asset.h"
#include "mle/shaders/model.h"

namespace mle {
class Material;

/// What the card needs to draw a model. The vertex shader gets its data by address and gl_VertexIndex.
struct Geometry {
    vk::Buffer indices;            ///< u16. Many models have the same one.
    u32 first_index = 0;           ///< Add it to first_index of a Lod.
    PositionPtr positions = 0;     ///< Of the vertices with first_vertex 0. Give first_vertex of a Submesh to the draw.
    AttributesPtr attributes = 0;  ///< The same
    SkinPtr skin = 0;              ///< The same, or 0 without a skeleton. With one, only its joints put the vertices where they belong.
    JointPtr joints = 0;           ///< One for each joint of the skeleton, or 0
    const cook::MeshInfo* mesh{};  ///< With the submeshes and levels of detail that are in these buffers
    mat4f to_model{1.0F};          ///< Comes first. It makes the box of a stand-in as large as the model, and changes nothing for a real one.
};

/// Something with triangles, and with a skeleton when it can move.
class Model final : public Asset {
  public:
    static constexpr auto KIND = cook::Kind::MESH;

    Model(assets::FrontHnd front, const cook::Part& part) :
        Asset(std::move(front), part) {}

    // Facts. When there is no such model, it is a box of one meter.

    /// Everywhere it gets, also while it moves, see cook::MeshInfo::box
    [[nodiscard]] const AABB& bounds() const { return info().box; }
    [[nodiscard]] const cook::MeshInfo& info() const { return facts<cook::MeshInfo>(); }
    /// The joints, or null when it cannot move
    [[nodiscard]] const cook::SkeletonInfo* skeleton() const;
    /// A place for something else, or null: weapon = model * pose of socket->joint * socket->transform
    [[nodiscard]] const cook::MeshInfo::Socket* socket(std::string_view name) const;

    /// The number that MeshInfo::Submesh::material has for a material of this file, to put another one in its place. The error has the names of
    /// all. Ask again when get() returns something else.
    [[nodiscard]] std::expected<u32, std::string> findMaterial(std::string_view name) const;

    /// To calculate the matrices of a pose on the processor, see SkeletonJoint. Empty until it is ready, and without a skeleton.
    [[nodiscard]] std::span<const std::array<vec4f, 3>> inverseBind() const { return inverse_bind_; }

    // For drawing, on the render thread

    [[nodiscard]] const Geometry& geometry() const { return geometry_; }
    /// The one for a Submesh of geometry(), by its number. It is ready when the model is.
    [[nodiscard]] const Material& material(u32 number) const;

  private:
    friend class Assets;

    [[nodiscard]] const cook::Part* alsoNeeds() const override;
    void show() override;
    /// The numbers of all materials in its submeshes, each only once
    [[nodiscard]] std::vector<u32> materialNumbers() const;

    std::vector<u32> materials_;  // The number of each one in needs_
    Geometry geometry_;
    std::shared_ptr<const Bytes> bytes_;  // For inverse_bind_
    std::span<const std::array<vec4f, 3>> inverse_bind_;
};
}  // namespace mle
