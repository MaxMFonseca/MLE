#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>

#include "mle/assets/AssetHnd.h"
#include "mle/assets/Model.h"
#include "mle/gpu/Buffer.h"
#include "mle/utils/Color.h"

namespace mle {
/// Triangles that a game makes while it runs: ground that somebody digs in, a path, the water in a glass.
///
/// ground_ = std::make_shared<const LiveMesh>(LiveMesh::CI{.name = "Ground", .material = grass_, .points = points, .indices = indices});
/// view.models.push_back({.live = ground_, .is_ground = true});
///
/// One never changes. For another shape make another one, also in every step: the pictures that still show the old one keep it. Large ground should be cut
/// into pieces of some meters, so that only those that change are made again, and only those that are seen are drawn. The borders have no gaps when both
/// sides have the same points there.
class LiveMesh final {
  public:
    struct Point {
        vec3f pos{0.0F};
        vec3f normal{0.0F, 0.0F, 1.0F};
        vec2f uv{0.0F};
        Color color = Color::WHITE;
    };
    struct CreateInfo {
        std::string name{};              ///< For debuggers and messages
        MaterialHnd material{};          ///< Its normal map has the x axis of the mesh as its own, as far as the normal lets it.
        std::span<const Point> points;   ///< At most 65,536
        std::span<const u16> indices{};  ///< Three for each triangle, around to the left for somebody who sees it
        /// Without it, exactly around the points. A larger one moves the middle, by which see-through things are sorted, see Scene. Nothing is seen
        /// outside of it.
        std::optional<AABB> box{};
    };
    using CI = CreateInfo;

    /// Any thread. When the numbers make no sense, the log says so and it is empty. Only a normal without a direction points up instead.
    explicit LiveMesh(const CI& ci);
    MLE_NO_COPY_MOVE(LiveMesh)
    ~LiveMesh() = default;

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] const AABB& bounds() const { return info_.box; }
    [[nodiscard]] const MaterialHnd& material() const { return material_; }

    // For drawing, on the render thread

    /// Until the end of this frame
    [[nodiscard]] const Geometry& geometry() const;

  private:
    /// In this many pictures it is in the memory of the frame. One that still is there after that gets its own on the card.
    static constexpr u32 YOUNG = 8;

    void point(vk::Buffer buffer, vk::DeviceAddress address, u64 offset) const;

    std::string name_;
    MaterialHnd material_;
    cook::MeshInfo info_;
    Bytes data_;
    u64 attributes_ = 0;  // Where they begin in the data. The positions come first.
    u64 indices_ = 0;
    // Only the render thread uses these.
    mutable Geometry geometry_;
    mutable BufferHnd buffer_;
    mutable u64 frame_ = 0;
    mutable u32 pictures_ = 0;
};
using LiveMeshPtr = std::shared_ptr<const LiveMesh>;
}  // namespace mle
