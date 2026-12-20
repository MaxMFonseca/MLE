#pragma once

#include <array>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "mle/math/Types3D.h"
#include "mle/utils/Enum.h"
#include "mle/utils/File.h"

namespace mle::cook {
constexpr u32 NONE = max<u32>();  ///< Instead of the number of a part when there is none

/// How hard cook() tries. FAST is for the work on a game, BEST for its release.
enum class Quality : u8 { FAST, BEST };

enum class Kind : u8 { MESH, SKELETON, CLIP, TEXTURE, MATERIAL };
/// Grows when cook() makes something else from the same source, or when the bytes of a kind have another meaning. Then every file with such a
/// part has to be cooked again.
constexpr std::array<u16, 5> KIND_VERSIONS{2, 2, 1, 1, 2};

/// First the scale, then the rotation, then the position.
struct Transform {
    vec3f position{0.0F};
    quat rotation{1.0F, 0.0F, 0.0F, 0.0F};
    vec3f scale{1.0F};

    [[nodiscard]] mat4f matrix() const;
    bool operator==(const Transform&) const = default;

    void fields(this auto& self, auto& archive) { archive(self.position, self.rotation, self.scale); }
};

// Each kind has facts, which are there as soon as the file is open, and data, which has to be loaded. The structs in the data are what the
// graphics card reads. data() cuts the data of a part into its arrays. They are empty when the bytes are not there.

/// A model: one object of a glTF file, with the scale, rotation and position that it has there. But as everywhere in the engine, z is up. The
/// front looks along -y and the left side along x, as in Blender.
struct MeshInfo {
    static constexpr usize MAX_LODS = 4;

    struct Lod {
        u32 first_index = 0;
        u32 indices = 0;

        void fields(this auto& self, auto& archive) { archive(self.first_index, self.indices); }
    };
    /// Triangles with the same material. Large ones are in several of these, because an index has 16 bits.
    struct Submesh {
        u32 material = NONE;   ///< The number of a part
        u32 first_vertex = 0;  ///< The indices count from this one.
        u32 vertices = 0;
        std::vector<Lod> lods{};  ///< The finest level of detail comes first. The coarse ones use a part of its vertices.

        void fields(this auto& self, auto& archive) { archive(self.material, self.first_vertex, self.vertices, self.lods); }
    };

    /// A place for something else, like the weapon in a hand or the flame of a torch. transform turns the axes of that thing into those of the
    /// joint or the model, so a model from a file fits without a turn.
    struct Socket {
        std::string name{};
        u32 joint = NONE;  ///< The number of one in the skeleton, or NONE when it only moves with the whole model
        Transform transform{};

        void fields(this auto& self, auto& archive) { archive(self.name, self.joint, self.transform); }
    };

    struct Attributes {
        vec2<i16> normal;   ///< See unpackDirection()
        vec2<i16> tangent;  ///< The same. The bitangent is cross(normal, tangent), and the lowest bit of y says that it is turned around.
        vec2f uv;
        vec4u8 color;  ///< Gamma-encoded (sRGB), alpha is not
    };
    struct Skin {
        vec4u8 joints;
        vec4u8 weights;  ///< Their sum is 255.
    };
    /// With a skeleton, the vertices are as they were in the file, and in its axes. Only its joints put them where they belong, also at rest.
    struct Data {
        std::span<const vec3f> positions;
        std::span<const Attributes> attributes;
        std::span<const Skin> skin;  ///< Empty without a skeleton
        std::span<const u16> indices;
    };
    /// Where these arrays begin in the data. The positions come first.
    struct Offsets {
        u64 attributes = 0;
        u64 skin = 0;
        u64 indices = 0;
    };

    /// With a skeleton: everywhere it gets, at rest and at the frames of the clips in the same file. Between two frames, and when somebody mixes
    /// clips, it may get a little further.
    AABB box{};
    Sphere sphere{};      ///< The same
    /// Around the positions in the data, so before any joint moves them. In each pose, the mesh is inside of what its joints make of this box.
    AABB unposed{};
    u32 skeleton = NONE;  ///< The number of a part
    u32 vertices = 0;     ///< In all submeshes together
    u32 indices = 0;      ///< In all submeshes and levels of detail
    /// For each level of detail about how different it looks, as a distance. Wrong normals, colors and coordinates count too. Something thin, like
    /// the string of a bow, counts little, and may be missing before this number says so. So count with three to four times as much.
    std::vector<f32> errors{};
    std::vector<Submesh> submeshes{};
    std::vector<Socket> sockets{};  ///< Sorted by name

    [[nodiscard]] u32 triangles(usize lod = 0) const;
    [[nodiscard]] Data data(std::span<const u8> bytes) const;
    [[nodiscard]] Offsets offsets() const;

    void fields(this auto& self, auto& archive) {
        archive(self.box, self.sphere, self.unposed, self.skeleton, self.vertices, self.indices, self.errors, self.submeshes, self.sockets);
    }
};

struct SkeletonInfo {
    static constexpr usize MAX_JOINTS = 256;

    struct Joint {
        std::string name{};
        u32 parent = NONE;
        Transform rest{};  ///< Relative to its parent, as the file shows the model without a clip

        void fields(this auto& self, auto& archive) { archive(self.name, self.parent, self.rest); }
    };
    struct Data {
        /// Three rows of a matrix for each joint. It turns the place of a vertex in the mesh into the one relative to the joint.
        std::span<const std::array<vec4f, 3>> inverse_bind;
    };

    /// Skeletons with the same one have the same joints: names, order and parents. So they can play the same clips.
    u64 joints_hash = 0;
    /// Parents come first. The first one has no name: it is everything in the file that is above the real ones, like the scale of an exporter, and
    /// it turns them to the axes of the engine.
    std::vector<Joint> joints;

    [[nodiscard]] Data data(std::span<const u8> bytes) const;

    void fields(this auto& self, auto& archive) { archive(self.joints_hash, self.joints); }
};

struct ClipInfo {
    struct Event {
        f32 time = 0.0F;
        std::string name{};

        void fields(this auto& self, auto& archive) { archive(self.time, self.name); }
    };
    /// The position, rotation or scale of a joint relative to its parent: offset + scale * sample / 65535. One that never changes has no
    /// samples, and offset is its value.
    struct Track {
        vec4f offset{0.0F};
        vec4f scale{0.0F};
        u32 column = NONE;  ///< Which one of the samples of a frame
    };
    struct Data {
        std::span<const Track> tracks;       ///< Position, rotation and scale of joint 0, then of joint 1 and so on
        std::span<const vec4<u16>> samples;  ///< `columns` for the first frame, then for the next one. Rotations never need to be turned around.
    };

    u32 skeleton = NONE;  ///< The number of the part with the joints that it moves. Its rest pose shows how long the bones are.
    u32 joints = 0;
    f32 duration = 0.0F;  ///< In seconds
    u32 frames = 0;       ///< With equal distances. The first one is the beginning, the last one the end.
    u32 columns = 0;      ///< Tracks that change
    bool loop = true;
    std::vector<Event> events{};  ///< Sorted by time

    [[nodiscard]] Data data(std::span<const u8> bytes) const;
    /// Each joint relative to its parent at a time from 0 to duration. `out` has a place for each joint, or for the first ones.
    void sample(const Data& data, f32 time, std::span<Transform> out) const;

    void fields(this auto& self, auto& archive) { archive(self.skeleton, self.joints, self.duration, self.frames, self.columns, self.loop, self.events); }
};

enum class TextureFormat : u8 { RGBA8, RGBA8_SRGB, BC4, BC5, BC7, BC7_SRGB };

struct TextureInfo {
    static constexpr u32 MAX_SIZE = 8192;  ///< Each thread that cooks one needs 700 MB.

    TextureFormat format = TextureFormat::RGBA8;
    u32 width = 0;
    u32 height = 0;
    u32 mips = 1;                ///< The largest one comes first.
    bool premultiplied = false;  ///< The colors are multiplied with alpha already, in linear light.

    [[nodiscard]] vec2u size(u32 mip) const { return glm::max(vec2u{width, height} >> mip, 1U); }
    /// Where a mip begins in the data, always at a multiple of 16
    [[nodiscard]] usize offset(u32 mip) const;
    [[nodiscard]] usize bytes(u32 mip) const;

    void fields(this auto& self, auto& archive) { archive(self.format, self.width, self.height, self.mips, self.premultiplied); }
};

/// What glTF says. Everything is there without loading.
struct MaterialInfo {
    enum class Alpha : u8 { OPAQUE, MASK, BLEND };

    vec4f base_color{1.0F};
    vec3f emissive{0.0F};  ///< With its strength, so it may be above 1
    f32 metallic = 1.0F;
    f32 roughness = 1.0F;
    f32 normal_scale = 1.0F;
    f32 occlusion_strength = 1.0F;
    Alpha alpha = Alpha::OPAQUE;
    f32 alpha_cutoff = 0.5F;  ///< For MASK
    bool double_sided = false;

    // Numbers of parts. A color and a number above are multiplied with their picture.
    u32 base_color_texture = NONE;
    u32 emissive_texture = NONE;
    u32 normal_texture = NONE;  ///< Only x and y. z is sqrt(1 - x * x - y * y).
    u32 orm_texture = NONE;     ///< Red is occlusion, green is roughness and blue is metallic.
    std::string replaced_by{};  ///< The meshes of this file have this one instead: "materials/witch_hair". Such a file may begin with this one.

    void fields(this auto& self, auto& archive) {
        archive(self.base_color, self.emissive, self.metallic, self.roughness, self.normal_scale, self.occlusion_strength, self.alpha, self.alpha_cutoff,
                self.double_sided, self.base_color_texture, self.emissive_texture, self.normal_texture, self.orm_texture, self.replaced_by);
    }
};

/// In the order of Kind
using PartInfo = std::variant<MeshInfo, SkeletonInfo, ClipInfo, TextureInfo, MaterialInfo>;

/// What stands behind # in a name: enemies/Pack1.glb#Walk
struct Part {
    std::string name{};
    u64 hash = 0;    ///< Of its facts and its data. Two files with the same picture inside have the same one.
    u64 offset = 0;  ///< 0 when it is shared
    u64 size = 0;
    PartInfo info{};

    [[nodiscard]] Kind kind() const { return as<Kind>(info.index()); }
    /// Its data is a file of its own, because many models may have the same picture. buildFolder() does this, cook() does not.
    [[nodiscard]] bool isShared() const { return offset == 0 && size > 0; }
    /// The name of that file for Files: shared/0123456789abcdef
    [[nodiscard]] std::string sharedName() const;

    void fields(this auto& self, auto& archive) { archive(self.name, self.hash, self.offset, self.size, self.info); }
};

/// The result of cook(): a file with all that is in one source, ready for the graphics card. The facts are in the front, which is some KB large.
/// Every number in there is checked by open(), so a damaged file is an error and never a crash.
class File final {
  public:
    struct Source {
        std::string name{};
        u64 hash = 0;  ///< 0 when there was no such file

        void fields(this auto& self, auto& archive) { archive(self.name, self.hash); }
    };

    /// A view: the bytes have to stay, and begin at a multiple of 16 like every vector. They are the whole file, or only its front. Then
    /// everything is there but data(). An error is a sentence about the file.
    static std::expected<File, std::string> open(std::span<const u8> bytes);
    /// Reads as much of a file as open() needs for the facts.
    static Expected<Bytes> readFront(OpenFile& file);

    [[nodiscard]] std::span<const Part> parts() const { return parts_; }
    /// The first one of its kind when the name is empty. A picture has only one part, without a name.
    [[nodiscard]] const Part* find(std::string_view name, Kind kind) const;
    /// What to tell somebody who asks for a part that does not exist: there is no clip "Wlk", did you mean "Walk"? There are Run and Walk
    [[nodiscard]] std::string whyMissing(std::string_view name, Kind kind) const;

    /// Empty without the whole file, and when the part is shared
    [[nodiscard]] std::span<const u8> data(const Part& part) const;
    /// For somebody who has read the data of a part by himself, because he has only the front or the part is shared. open() does this for
    /// everything in a whole file.
    [[nodiscard]] bool isIntact(const Part& part, std::span<const u8> data) const;

    /// Of the whole file in bytes, also when only its front is there
    [[nodiscard]] u64 size() const { return size_; }
    [[nodiscard]] Quality quality() const { return quality_; }
    /// Every file that cook() has read, or has looked for. The first one is the source itself.
    [[nodiscard]] std::span<const Source> sources() const { return sources_; }
    /// Of the sources and of everything else that decides what cook() makes of them.
    [[nodiscard]] u64 sourceHash() const { return source_hash_; }

  private:
    std::span<const u8> bytes_;  // Empty without the whole file
    std::vector<Part> parts_;
    std::vector<Source> sources_;
    u64 size_ = 0;
    u64 source_hash_ = 0;
    Quality quality_ = Quality::FAST;
};

/// A normal or a tangent of a mesh. The same in GLSL, after vec2 p = unpackSnorm2x16(packed):
///
/// vec3 v = vec3(p, 1.0 - abs(p.x) - abs(p.y));
/// v.xy += vec2(v.x < 0.0 ? 1.0 : -1.0, v.y < 0.0 ? 1.0 : -1.0) * max(-v.z, 0.0);
/// return normalize(v);
[[nodiscard]] vec3f unpackDirection(vec2<i16> packed);
}  // namespace mle::cook
