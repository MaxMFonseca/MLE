#include "LiveMesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include "mle/cook/Math.h"
#include "mle/core/Logger.h"
#include "mle/gpu/Gpu.h"

namespace mle {
namespace {
constexpr u64 ALIGNMENT = 16;  // Of MLE_PTR

u64 aligned(u64 offset) {
    return (offset + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
}
template <typename V>
bool isFinite(const V& v) {
    return !glm::any(glm::isnan(v)) && !glm::any(glm::isinf(v));
}
}  // namespace

LiveMesh::LiveMesh(const CI& ci) :
    name_(ci.name.empty() ? "LiveMesh" : ci.name),
    material_(ci.material) {
    const bool is_fine = ci.points.size() <= usize{std::numeric_limits<u16>::max()} + 1 && ci.indices.size() % 3 == 0 &&
                         std::ranges::all_of(ci.indices, [&](u16 i) { return i < ci.points.size(); }) &&
                         std::ranges::all_of(ci.points, [](const Point& p) { return isFinite(p.pos) && isFinite(p.uv) && isFinite(vec4f{p.color}); }) &&
                         (!ci.box || (isFinite(ci.box->min()) && isFinite(ci.box->max())));
    if (!is_fine) {
        MLE_E("{}: these are no triangles, or some numbers are not finite: {} points and {} indices", name_, ci.points.size(), ci.indices.size());
    }
    const auto points = is_fine ? ci.points : std::span<const Point>{};
    const auto indices = is_fine ? ci.indices : std::span<const u16>{};

    std::vector<vec3f> positions;
    std::vector<cook::MeshInfo::Attributes> attributes;
    positions.reserve(points.size());
    attributes.reserve(points.size());
    for (const Point& p : points) {
        const f32 length = glm::length(p.normal);
        const vec3f normal = length > 1e-6F && std::isfinite(length) ? p.normal / length : vec3f{0.0F, 0.0F, 1.0F};
        const vec3f axis = std::abs(normal.x) < 0.99F ? vec3f{1.0F, 0.0F, 0.0F} : vec3f{0.0F, 1.0F, 0.0F};
        auto tangent = cook::packDirection(glm::normalize(axis - (normal * glm::dot(axis, normal))));
        if (tangent.y % 2 != 0) {  // The lowest bit would turn the bitangent around.
            --tangent.y;
        }
        positions.push_back(p.pos);
        attributes.push_back({.normal = cook::packDirection(normal),
                              .tangent = tangent,
                              .uv = p.uv,
                              .color = vec4u8{glm::round(glm::clamp(vec4f{p.color}, 0.0F, 1.0F) * 255.0F)}});
    }
    info_.box = is_fine && ci.box ? *ci.box : positions.empty() ? AABB{vec3f{0.0F}, vec3f{0.0F}} : AABB::fromPoints(positions);
    info_.unposed = info_.box;
    info_.vertices = as<u32>(positions.size());
    info_.indices = as<u32>(indices.size());
    if (!indices.empty()) {
        info_.submeshes.push_back({.material = 0, .vertices = info_.vertices, .lods = {{.indices = info_.indices}}});
    }

    attributes_ = aligned(std::span{positions}.size_bytes());
    indices_ = aligned(attributes_ + std::span{attributes}.size_bytes());
    data_.resize(indices_ + indices.size_bytes());
    const auto write = [&](u64 offset, const auto& values) {
        if (!values.empty()) {
            std::memcpy(data_.data() + offset, values.data(), std::span{values}.size_bytes());
        }
    };
    write(0, positions);
    write(attributes_, attributes);
    write(indices_, indices);
    geometry_.mesh = &info_;
    geometry_.number = Geometry::nextNumber();
}

void LiveMesh::point(vk::Buffer buffer, vk::DeviceAddress address, u64 offset) const {
    geometry_.indices = buffer;
    geometry_.first_index = as<u32>((offset + indices_) / sizeof(u16));
    geometry_.positions = address;
    geometry_.attributes = address + attributes_;
}

const Geometry& LiveMesh::geometry() const {
    auto& gpu = Gpu::i();
    const u64 frame = gpu.frame().number();
    if (info_.submeshes.empty() || frame_ == frame) {
        return geometry_;
    }
    frame_ = frame;
    if (buffer_ && buffer_->ready()) {
        point(buffer_->vk(), buffer_->address(), 0);
        return geometry_;
    }
    // Something that changes all the time would only fill the card with buffers for one picture.
    if (++pictures_ == YOUNG) {
        if (auto buffer = gpu.upload(BufferCI{.name = name_}, Bytes{data_})) {
            buffer_ = std::move(*buffer);
        }
    }
    const auto memory = gpu.frame().alloc<u8>(data_.size());
    std::memcpy(memory.cpu, data_.data(), data_.size());
    point(memory.buffer, memory.gpu, memory.offset);
    return geometry_;
}
}  // namespace mle
