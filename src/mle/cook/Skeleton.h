#pragma once

#include <algorithm>
#include <array>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Gltf.h"
#include "Math.h"

namespace mle::cook {
/// A skin of a glTF file, while everything that needs it is cooked.
struct Skeleton {
    using Matrix = std::array<vec4f, 3>;  // Its rows. The fourth one is always 0, 0, 0, 1.

    SkeletonInfo info;
    std::vector<Transform> rest;
    std::vector<Matrix> inverse_bind;
    u32 part = NONE;

    std::vector<std::vector<const cgltf_node*>> nodes;  ///< For each joint what moves it relative to its parent. The last one is the joint itself.
    std::vector<u8> joint_of;                           ///< For each joint of the skin its number in here
    /// For every pose that the model has in this file, and every joint: from the place of a vertex in the mesh to the one in the model
    std::vector<std::vector<Matrix>> poses;

    static std::expected<Skeleton, std::string> make(const cgltf_skin& skin);

    /// How much work a pose is
    [[nodiscard]] usize countNodes() const;
    [[nodiscard]] bool has(const cgltf_node* joint) const;
    /// The number of a joint, or NONE
    [[nodiscard]] u32 find(std::string_view joint) const;
    /// Adds each joint relative to its parent, when transform_of says where a node is.
    template <typename TransformOf>
    void pose(const TransformOf& transform_of, std::vector<Transform>& out) const {
        for (const auto& way : nodes) {
            if (const bool is_root = &way == nodes.data(); !is_root && way.size() == 1) {
                out.push_back(transform_of(*way[0]));
            } else {
                mat4f m = is_root ? TO_ENGINE : mat4f{1.0F};
                std::ranges::for_each(way, [&](const cgltf_node* node) { m *= transform_of(*node).matrix(); });
                out.push_back(decompose(m));
            }
        }
    }
    [[nodiscard]] std::vector<mat4f> toModel(std::span<const Transform> pose) const;
    void addPose(std::span<const Transform> pose);
    /// Of the model, more or less
    [[nodiscard]] f32 size() const;
    [[nodiscard]] Bytes data() const;
};
}  // namespace mle::cook
