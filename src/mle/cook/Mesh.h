#pragma once

#include <expected>
#include <optional>
#include <span>
#include <string>
#include <utility>

#include "Skeleton.h"

namespace mle::cook {
/// What has to be read for a mesh. Many primitives may share one list of vertices, so this can be much more than there is in the file.
struct Amount {
    usize corners = 0;  // Of all triangles
    usize vertices = 0;
};
Amount amountOf(const cgltf_mesh& mesh);

/// Whether the textures of a material lie on a mesh in different ways. Then only the first one is right, because a mesh has one set of coordinates.
bool needsMoreUvs(const cgltf_material& material);

/// Makes a mesh of a node, or nothing when it has no triangles. The skeleton is the one of its skin, if it has one. `materials` are the
/// numbers of the parts, for each material of the file. With more than `max_moved` vertices in all poses together, it is an error.
std::expected<std::optional<std::pair<MeshInfo, Bytes>>, std::string> cookMesh(const Gltf& gltf, const cgltf_node& node, const Skeleton* skeleton,
                                                                               std::span<const u32> materials, const Options& options, usize max_moved);
}  // namespace mle::cook
