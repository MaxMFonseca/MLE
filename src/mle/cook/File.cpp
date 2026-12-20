#include "File.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <type_traits>

#include "Builder.h"
#include "Names.h"
#include "mle/core/Assert.h"
#include "mle/core/Words.h"
#include "mle/utils/Archive.h"
#include "mle/utils/String.h"

namespace mle::cook {
namespace {
const char* const NO_FILE = "this is no cooked file, or only a part of one";
const char* const DAMAGED = "this file is damaged";
const char* const OTHER_VERSION = "another version of MLE has made this file, so it has to be cooked again";

/// Cuts bytes into arrays, or only adds up how many it would need.
class Arrays final {
  public:
    explicit Arrays(std::span<const u8> bytes) :
        bytes_(bytes) {
        MLE_CHECK(rAs<usize>(bytes.data()) % ALIGNMENT == 0, "the data of a cooked file has to begin at a multiple of {}", ALIGNMENT);
    }

    template <typename T>
    std::span<const T> next(u64 count) {
        const u64 begin = aligned(size_);
        size_ = begin + (count * sizeof(T));
        return size_ <= bytes_.size() ? std::span{rAs<const T*>(bytes_.data() + begin), as<usize>(count)} : std::span<const T>{};
    }
    [[nodiscard]] u64 size() const { return size_; }

  private:
    std::span<const u8> bytes_;
    u64 size_ = 0;
};

MeshInfo::Data cut(const MeshInfo& info, Arrays& arrays) {
    return {
        .positions = arrays.next<vec3f>(info.vertices),
        .attributes = arrays.next<MeshInfo::Attributes>(info.vertices),
        .skin = arrays.next<MeshInfo::Skin>(info.skeleton == NONE ? 0 : info.vertices),
        .indices = arrays.next<u16>(info.indices),
    };
}
SkeletonInfo::Data cut(const SkeletonInfo& info, Arrays& arrays) {
    return {.inverse_bind = arrays.next<std::array<vec4f, 3>>(info.joints.size())};
}
ClipInfo::Data cut(const ClipInfo& info, Arrays& arrays) {
    return {
        .tracks = arrays.next<ClipInfo::Track>(u64{info.joints} * 3),
        .samples = arrays.next<vec4<u16>>(u64{info.frames} * info.columns),
    };
}
void cut(const TextureInfo& info, Arrays& arrays) {
    for (u32 mip = 0; mip < info.mips; ++mip) {
        arrays.next<u8>(info.bytes(mip));
    }
}
void cut(const MaterialInfo& /*info*/, Arrays& /*arrays*/) {
}

u64 dataSize(const PartInfo& info) {
    Arrays arrays{{}};
    std::visit([&](const auto& i) { cut(i, arrays); }, info);
    return arrays.size();
}

/// Whether the numbers in the facts fit to each other and to the other parts.
class Checker final {
  public:
    explicit Checker(std::span<const Part> parts) :
        parts_(parts) {}

    [[nodiscard]] bool operator()(const MeshInfo& info) const {
        const usize lods = info.errors.size();
        u64 vertices = 0;
        u64 indices = 0;
        for (const auto& submesh : info.submeshes) {
            if (!is(submesh.material, Kind::MATERIAL) || !isIn(submesh.first_vertex, submesh.vertices, info.vertices) || submesh.vertices > max<u16>() ||
                submesh.lods.size() != lods) {
                return false;
            }
            vertices += submesh.vertices;
            for (const auto& lod : submesh.lods) {
                if (!isIn(lod.first_index, lod.indices, info.indices) || lod.indices % 3 != 0) {
                    return false;
                }
                indices += lod.indices;
            }
        }
        if (!is(info.skeleton, Kind::SKELETON)) {
            return false;
        }
        const usize joints = info.skeleton != NONE ? std::get<SkeletonInfo>(parts_[info.skeleton].info).joints.size() : 0;
        const bool has_joints = std::ranges::all_of(info.sockets, [&](const auto& socket) { return socket.joint == NONE || socket.joint < joints; });
        // With the right sums, nobody can ask for the same million indices a million times.
        return has_joints && lods > 0 && lods <= MeshInfo::MAX_LODS && vertices == info.vertices && indices == info.indices;
    }
    [[nodiscard]] bool operator()(const SkeletonInfo& info) const {
        const usize count = info.joints.size();
        for (usize i = 0; i < count; ++i) {
            if (i == 0 ? info.joints[i].parent != NONE : info.joints[i].parent >= i) {
                return false;
            }
        }
        return count > 0 && count <= SkeletonInfo::MAX_JOINTS;
    }
    [[nodiscard]] bool operator()(const ClipInfo& info) const {
        return info.skeleton != NONE && is(info.skeleton, Kind::SKELETON) && info.joints == std::get<SkeletonInfo>(parts_[info.skeleton].info).joints.size() &&
               info.columns <= info.joints * 3 && info.frames > 0 && std::isfinite(info.duration) && info.duration >= 0.0F;
    }
    [[nodiscard]] bool operator()(const TextureInfo& info) const {
        const u32 longer = std::max(info.width, info.height);
        return info.format <= TextureFormat::BC7_SRGB && std::min(info.width, info.height) > 0 && longer <= TextureInfo::MAX_SIZE && info.mips > 0 &&
               info.mips <= as<u32>(std::bit_width(longer));
    }
    [[nodiscard]] bool operator()(const MaterialInfo& info) const {
        return info.alpha <= MaterialInfo::Alpha::BLEND && is(info.base_color_texture, Kind::TEXTURE) && is(info.emissive_texture, Kind::TEXTURE) &&
               is(info.normal_texture, Kind::TEXTURE) && is(info.orm_texture, Kind::TEXTURE);
    }

  private:
    [[nodiscard]] bool is(u32 part, Kind kind) const { return part == NONE || (part < parts_.size() && parts_[part].kind() == kind); }
    static bool isIn(u32 first, u32 count, u32 end) { return first <= end && count <= end - first; }

    std::span<const Part> parts_;
};
}  // namespace

mat4f Transform::matrix() const {
    mat4f ret = glm::mat4_cast(rotation);
    for (glm::length_t i = 0; i < 3; ++i) {
        ret[i] *= scale[i];
    }
    ret[3] = vec4f{position, 1.0F};
    return ret;
}

u32 MeshInfo::triangles(usize lod) const {
    u32 ret = 0;
    for (const auto& submesh : submeshes) {
        ret += submesh.lods[lod].indices / 3;
    }
    return ret;
}

MeshInfo::Data MeshInfo::data(std::span<const u8> bytes) const {
    Arrays arrays{bytes};
    return cut(*this, arrays);
}

MeshInfo::Offsets MeshInfo::offsets() const {
    Offsets ret;
    ret.attributes = aligned(u64{vertices} * sizeof(vec3f));
    ret.skin = aligned(ret.attributes + (u64{vertices} * sizeof(Attributes)));
    ret.indices = aligned(ret.skin + (skeleton == NONE ? 0 : u64{vertices} * sizeof(Skin)));
    return ret;
}

SkeletonInfo::Data SkeletonInfo::data(std::span<const u8> bytes) const {
    Arrays arrays{bytes};
    return cut(*this, arrays);
}

ClipInfo::Data ClipInfo::data(std::span<const u8> bytes) const {
    Arrays arrays{bytes};
    return cut(*this, arrays);
}

void ClipInfo::sample(const Data& data, f32 time, std::span<Transform> out) const {
    const f32 at = duration > 0.0F ? std::clamp(time / duration, 0.0F, 1.0F) * as<f32>(frames - 1) : 0.0F;
    const usize first = std::min(as<usize>(at), as<usize>(frames - 1));
    const usize second = std::min(first + 1, as<usize>(frames - 1));
    const f32 blend = at - as<f32>(first);
    const auto value = [&](const Track& track) {
        if (track.column == NONE) {
            return track.offset;
        }
        const auto in = [&](usize frame) { return vec4f{data.samples[(frame * columns) + track.column]}; };
        return track.offset + (track.scale * glm::mix(in(first), in(second), blend) / 65535.0F);
    };
    for (usize i = 0; i < std::min<usize>(joints, out.size()); ++i) {
        const auto rotation = value(data.tracks[(i * 3) + 1]);
        out[i] = {
            .position = vec3f{value(data.tracks[i * 3])},
            .rotation = glm::normalize(quat{rotation.w, rotation.x, rotation.y, rotation.z}),
            .scale = vec3f{value(data.tracks[(i * 3) + 2])},
        };
    }
}

usize TextureInfo::bytes(u32 mip) const {
    const vec2u s = size(mip);
    if (format == TextureFormat::RGBA8 || format == TextureFormat::RGBA8_SRGB) {
        return usize{s.x} * s.y * 4;
    }
    const vec2u blocks = (s + 3U) / 4U;
    return usize{blocks.x} * blocks.y * (format == TextureFormat::BC4 ? 8 : 16);
}

usize TextureInfo::offset(u32 mip) const {
    u64 ret = 0;
    for (u32 i = 0; i < mip; ++i) {
        ret = aligned(ret + bytes(i));
    }
    return ret;
}

vec3f unpackDirection(vec2<i16> packed) {
    const vec2f p = glm::max(vec2f{packed} / 32767.0F, -1.0F);
    vec3f v{p, 1.0F - std::abs(p.x) - std::abs(p.y)};
    const f32 fold = std::max(-v.z, 0.0F);
    v.x += v.x < 0.0F ? fold : -fold;
    v.y += v.y < 0.0F ? fold : -fold;
    return glm::normalize(v);
}

std::string Part::sharedName() const {
    return fmt::format("{}{:016x}", Words::SHARED, hash);
}

std::expected<File, std::string> File::open(std::span<const u8> bytes) {
    Header header;
    const auto magic = header.magic;
    const auto version = header.version;
    if (bytes.size() < sizeof(Header)) {
        return std::unexpected(NO_FILE);
    }
    std::memcpy(&header, bytes.data(), sizeof(Header));
    if (header.magic != magic) {
        return std::unexpected(NO_FILE);
    }
    if (header.version != version) {
        return std::unexpected(OTHER_VERSION);
    }
    if (header.front_size < sizeof(Header) || header.front_size > header.size || header.size < bytes.size()) {
        return std::unexpected(DAMAGED);
    }
    if (header.front_size > bytes.size()) {
        return std::unexpected(NO_FILE);
    }
    const auto front = bytes.subspan(sizeof(Header), header.front_size - sizeof(Header));
    if (header.content_hash != hashOf(header, front) || header.quality > as<u32>(Quality::BEST)) {
        return std::unexpected(DAMAGED);
    }

    File ret;
    ret.bytes_ = bytes.size() == header.size ? bytes : std::span<const u8>{};
    ret.size_ = header.size;
    ret.source_hash_ = header.source_hash;
    ret.quality_ = as<Quality>(header.quality);
    Reader reader{front};
    std::remove_cv_t<decltype(KIND_VERSIONS)> versions{};
    for (auto& v : versions) {
        reader(v);
    }
    reader(ret.sources_, ret.parts_);
    if (!reader.done() || ret.sources_.empty()) {
        return std::unexpected(versions == KIND_VERSIONS ? DAMAGED : OTHER_VERSION);  // There, the facts may have had another form.
    }
    u64 end = header.front_size;
    for (const auto& part : ret.parts_) {
        if (versions.at(part.info.index()) != KIND_VERSIONS.at(part.info.index())) {
            return std::unexpected(OTHER_VERSION);
        }
        if (!std::visit(Checker{ret.parts_}, part.info) || part.size != dataSize(part.info)) {
            return std::unexpected(DAMAGED);
        }
        if (part.isShared() && part.kind() == Kind::TEXTURE) {
            continue;
        }
        const bool fits = part.offset == aligned(end) && part.offset <= header.size && part.size <= header.size - part.offset;
        end = part.offset + part.size;
        if (!fits || (!ret.bytes_.empty() && !ret.isIntact(part, ret.data(part)))) {
            return std::unexpected(DAMAGED);
        }
    }
    return ret;
}

Expected<Bytes> File::readFront(OpenFile& file) {
    constexpr usize USUAL_SIZE = 4096;  // Then nobody has to read twice.
    Bytes ret(USUAL_SIZE);
    auto size_r = file.read(0, ret);
    if (Header header; size_r && *size_r == ret.size()) {
        std::memcpy(&header, ret.data(), sizeof(Header));
        if (header.front_size > ret.size() && header.front_size <= file.size()) {
            ret.resize(header.front_size);
            size_r = file.read(0, ret);
        }
    }
    ret.resize(size_r.value_or(0));
    return size_r ? Expected<Bytes>{std::move(ret)} : std::unexpected(size_r.error());
}

const Part* File::find(std::string_view name, Kind kind) const {
    const auto it = std::ranges::find_if(parts_, [&](const Part& part) { return part.kind() == kind && (name.empty() || part.name == name); });
    return it != parts_.end() ? &*it : nullptr;
}

std::string File::whyMissing(std::string_view name, Kind kind) const {
    std::vector<std::string> names;
    for (const auto& part : parts_) {
        if (part.kind() == kind) {
            names.push_back(part.name);
        }
    }
    return thereIsNo(toLower(enumName(kind)), name, names);
}

std::span<const u8> File::data(const Part& part) const {
    return bytes_.empty() || part.isShared() ? std::span<const u8>{} : bytes_.subspan(as<usize>(part.offset), as<usize>(part.size));
}

bool File::isIntact(const Part& part, std::span<const u8> data) const {
    if (data.size() != part.size || hashOf(part.info, data) != part.hash) {
        return false;
    }
    if (const auto* const clip = std::get_if<ClipInfo>(&part.info)) {
        return std::ranges::all_of(clip->data(data).tracks, [&](const auto& track) { return track.column == NONE || track.column < clip->columns; });
    }
    const auto* const mesh = std::get_if<MeshInfo>(&part.info);
    if (mesh == nullptr) {
        return true;
    }
    // The graphics card does not look whether there is such a vertex or joint.
    const auto arrays = mesh->data(data);
    for (const auto& submesh : mesh->submeshes) {
        for (const auto& lod : submesh.lods) {
            if (std::ranges::any_of(arrays.indices.subspan(lod.first_index, lod.indices), [&](u16 index) { return index >= submesh.vertices; })) {
                return false;
            }
        }
    }
    const usize joints = mesh->skeleton == NONE ? 0 : std::get<SkeletonInfo>(parts_[mesh->skeleton].info).joints.size();
    return std::ranges::all_of(arrays.skin, [&](const auto& skin) { return std::max({skin.joints.x, skin.joints.y, skin.joints.z, skin.joints.w}) < joints; });
}
}  // namespace mle::cook
