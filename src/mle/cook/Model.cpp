#include "Model.h"

#include <algorithm>
#include <map>
#include <span>
#include <string_view>
#include <tuple>
#include <vector>

#include "Clip.h"
#include "Gltf.h"
#include "Mesh.h"
#include "Names.h"
#include "Skeleton.h"
#include "Texture.h"
#include "mle/core/Logger.h"

namespace mle::cook {
namespace {
class Model final {
  public:
    using Done = std::expected<void, std::string>;

    Model(Gltf gltf, const FileSettings& settings, const Options& options, Quality quality, const ReadFn& read, Builder& out) :
        gltf_(std::move(gltf)),
        settings_(settings),
        options_(options),
        quality_(quality),
        read_(read),
        out_(out) {}

    Done run() {
        for (const std::string_view name : std::span{gltf_->extensions_used, gltf_->extensions_used_count}) {
            if (name == "KHR_materials_pbrSpecularGlossiness" || name == "EXT_mesh_gpu_instancing") {
                MLE_W("{}: this file uses {}, which is left out, so it looks different", gltf_.name(), name);
            }
        }
        for (const auto step : {&Model::addSkeletons, &Model::addClips, &Model::addMaterials, &Model::addMeshes}) {
            if (auto done_r = (this->*step)(); !done_r) {
                return done_r;
            }
        }
        return out_.parts().empty() ? fail("there is no mesh, no skeleton and no material in this file") : Done{};
    }

  private:
    [[nodiscard]] std::unexpected<std::string> fail(std::string_view text) const { return std::unexpected(fmt::format("{}: {}", gltf_.name(), text)); }
    static std::string nameOr(const char* name, const char* other) { return name != nullptr && *name != '\0' ? name : other; }
    /// Whether there was enough left
    static bool take(usize& left, usize count) {
        const bool ret = count <= left;
        left -= ret ? count : 0;
        return ret;
    }

    Done addSkeletons() {
        for (const auto& skin : std::span{gltf_->skins, gltf_->skins_count}) {
            auto skeleton_r = Skeleton::make(skin);
            if (!skeleton_r) {
                return fail(skeleton_r.error());
            }
            const usize matrices = skin.inverse_bind_matrices != nullptr ? skin.inverse_bind_matrices->count : 0;
            if (!take(poses_left_, skeleton_r->countNodes() + matrices)) {
                return fail("all skeletons together have too many joints");
            }
            skeletons_.push_back(std::move(*skeleton_r));
        }
        for (usize i = 0; i < skeletons_.size(); ++i) {
            skeletons_[i].part = out_.add(nameOr(gltf_->skins[i].name, "Skeleton"), skeletons_[i].info, skeletons_[i].data());
        }
        return {};
    }

    Done addClips() {
        std::vector<std::string> names;
        for (const auto& animation : std::span{gltf_->animations, gltf_->animations_count}) {
            const auto name = nameOr(animation.name, "Clip");
            const usize before = names.size();
            usize keys = 0;
            for (const auto& channel : std::span{animation.channels, animation.channels_count}) {
                keys += channel.sampler->output->count;
            }
            for (auto& skeleton : skeletons_) {
                if (!take(keys_left_, keys)) {
                    return fail("all clips together have too many keys");
                }
                auto clip_r = cookClip(animation, skeleton, poses_left_ / skeleton.countNodes());
                if (!clip_r) {
                    return fail(fmt::format("the clip \"{}\": {}", name, clip_r.error()));
                }
                if (!*clip_r) {
                    continue;
                }
                auto& [info, data] = **clip_r;
                poses_left_ -= info.frames * skeleton.countNodes();
                info.skeleton = skeleton.part;
                if (info.columns == 0 && info.frames > 1) {
                    MLE_W("{}: the clip \"{}\" never moves the skeleton \"{}\"", gltf_.name(), name, out_.parts()[skeleton.part].name);
                }
                if (auto done_r = applySettings(name, info); !done_r) {
                    return done_r;
                }
                out_.add(name, std::move(info), std::move(data));
                names.push_back(name);
            }
            if (names.size() == before) {
                MLE_W("{}: the clip \"{}\" moves no skeleton, so it is left out", gltf_.name(), name);
            }
        }
        for (const auto& [name, clip] : settings_.clips) {
            if (!std::ranges::contains(names, name)) {
                return std::unexpected(settings_.mistake({"clips", name}, thereIsNo("clip", name, names)));
            }
        }
        return {};
    }

    Done applySettings(const std::string& clip, ClipInfo& info) const {
        const auto it = settings_.clips.find(clip);
        if (it == settings_.clips.end()) {
            return {};
        }
        info.loop = it->second.loop;
        for (const auto& [time, name] : it->second.events) {
            if (time > info.duration) {
                return std::unexpected(settings_.mistake({"clips", clip, "events"},
                                                         fmt::format("\"{}\" at {} never happens, because the clip ends at {}", name, time, info.duration)));
            }
            info.events.push_back({.time = time, .name = name});
        }
        std::ranges::stable_sort(info.events, {}, &ClipInfo::Event::time);
        return {};
    }

    Done addMaterials() {
        std::vector<std::string> names;
        for (const auto& material : std::span{gltf_->materials, gltf_->materials_count}) {
            const auto& pbr = material.pbr_metallic_roughness;
            const bool has_pbr = material.has_pbr_metallic_roughness != 0;
            const f32 strength = material.has_emissive_strength != 0 ? material.emissive_strength.emissive_strength : 1.0F;
            const auto alpha = material.alpha_mode == cgltf_alpha_mode_mask    ? MaterialInfo::Alpha::MASK
                               : material.alpha_mode == cgltf_alpha_mode_blend ? MaterialInfo::Alpha::BLEND
                                                                               : MaterialInfo::Alpha::OPAQUE;
            MaterialInfo info{
                .emissive = vec3f{material.emissive_factor[0], material.emissive_factor[1], material.emissive_factor[2]} * strength,
                .normal_scale = material.normal_texture.texture != nullptr ? material.normal_texture.scale : 1.0F,
                .occlusion_strength = material.occlusion_texture.texture != nullptr ? material.occlusion_texture.scale : 1.0F,
                .alpha = alpha,
                .alpha_cutoff = material.alpha_cutoff,
                .double_sided = material.double_sided != 0,
            };
            if (has_pbr) {
                info.base_color = {pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2], pbr.base_color_factor[3]};
                info.metallic = pbr.metallic_factor;
                info.roughness = pbr.roughness_factor;
            }
            const auto name = nameOr(material.name, "Material");
            if (needsMoreUvs(material)) {
                MLE_W("{}: the textures of the material \"{}\" lie in different ways on a mesh, but MLE has only one for all of them", gltf_.name(), name);
            }
            const auto add = [&](const char* role, u32& part, TextureUse use, const cgltf_texture_view& view,
                                 const cgltf_texture_view* occlusion = nullptr) -> Done {
                const auto part_r =
                    texture(gltf_->materials_count > 1 ? fmt::format("{}.{}", name, role) : role, use, alpha != MaterialInfo::Alpha::OPAQUE, view, occlusion);
                part = part_r.value_or(NONE);
                return part_r ? Done{} : fail(fmt::format("the material \"{}\", {}: {}", name, role, part_r.error()));
            };
            for (const auto& done_r : {add("baseColor", info.base_color_texture, TextureUse::COLOR, pbr.base_color_texture),
                                       add("emissive", info.emissive_texture, TextureUse::COLOR, material.emissive_texture),
                                       add("normal", info.normal_texture, TextureUse::NORMAL, material.normal_texture),
                                       add("orm", info.orm_texture, TextureUse::DATA, pbr.metallic_roughness_texture, &material.occlusion_texture)}) {
                if (!done_r) {
                    return done_r;
                }
            }
            if (const auto it = settings_.materials.find(name); it != settings_.materials.end()) {
                info.replaced_by = it->second;
            }
            names.push_back(name);
            materials_.push_back(out_.add(name, std::move(info)));
        }
        for (const auto& [name, other] : settings_.materials) {
            if (!std::ranges::contains(names, name)) {
                return std::unexpected(settings_.mistake({"materials", name}, thereIsNo("material", name, names)));
            }
        }
        return {};
    }

    /// The number of the part with this texture, or NONE when the material has none. Two materials with the same picture share it.
    std::expected<u32, std::string> texture(std::string name, TextureUse use, bool has_alpha, const cgltf_texture_view& view,
                                            const cgltf_texture_view* occlusion) {
        const auto image_of = [](const cgltf_texture_view* v) -> const cgltf_image* {
            return v != nullptr && v->texture != nullptr ? v->texture->image : nullptr;
        };
        const auto* const image = image_of(&view);
        const auto* const other = image_of(occlusion);
        if (image == nullptr && other == nullptr) {
            const bool is_unknown = view.texture != nullptr || (occlusion != nullptr && occlusion->texture != nullptr);
            return is_unknown ? std::unexpected("the picture has a format that MLE cannot read. Export it as PNG or JPEG")
                              : std::expected<u32, std::string>{NONE};
        }
        const auto [it, is_new] = textures_.try_emplace({use, use == TextureUse::COLOR && has_alpha, image, other}, NONE);
        if (!is_new) {
            return it->second;
        }
        const auto read = [&](const cgltf_image& from) -> std::expected<Picture, std::string> {
            const auto bytes_r = gltf_.image(from, read_);
            if (!bytes_r) {
                return std::unexpected(bytes_r.error());
            }
            return readPicture(*bytes_r).transform_error([](const std::string& e) { return fmt::format("the picture {}", e); });
        };
        auto picture_r = read(image != nullptr ? *image : *other);
        auto occlusion_r = other != nullptr && other != image && image != nullptr ? read(*other) : std::expected<Picture, std::string>{Picture{}};
        if (!picture_r || !occlusion_r) {
            return std::unexpected(!picture_r ? picture_r.error() : occlusion_r.error());
        }
        const vec2u size = glm::max(picture_r->size, occlusion_r->size);
        if (!take(pixels_left_, usize{size.x} * size.y)) {
            return std::unexpected("all pictures together have too many pixels, only 500 million are possible");
        }
        if (use == TextureUse::DATA) {
            enlarge(*picture_r, size);
            if (!occlusion_r->pixels.empty()) {
                enlarge(*occlusion_r, size);
            }
            packOrm(*picture_r, image != nullptr, other != nullptr, *occlusion_r);
        }
        if (use == TextureUse::COLOR && !has_alpha) {
            std::ranges::for_each(picture_r->pixels, [](vec4u8& pixel) { pixel.a = 255; });
        }
        auto options = options_;
        options.use = use;
        options.premultiplied = false;
        auto [info, data] = cookTexture(*picture_r, options, quality_);
        return it->second = out_.add(std::move(name), info, std::move(data));
    }

    /// Repeats pixels until a picture has this size.
    static void enlarge(Picture& picture, vec2u size) {
        if (picture.size == size) {
            return;
        }
        Picture ret{.size = size, .pixels = std::vector<vec4u8>(usize{size.x} * size.y)};
        for (usize i = 0; i < ret.pixels.size(); ++i) {
            const usize x = i % size.x * picture.size.x / size.x;
            const usize y = i / size.x * picture.size.y / size.y;
            ret.pixels[i] = picture.pixels[(y * picture.size.x) + x];
        }
        picture = std::move(ret);
    }

    /// Puts occlusion into red. Numbers that nobody has painted are 1. `occlusion` is empty when it is in the same picture.
    static void packOrm(Picture& picture, bool has_roughness, bool has_occlusion, const Picture& occlusion) {
        for (usize i = 0; i < picture.pixels.size(); ++i) {
            auto& pixel = picture.pixels[i];
            const u8 red = occlusion.pixels.empty() ? pixel.r : occlusion.pixels[i].r;
            pixel = {has_occlusion ? red : 255, has_roughness ? pixel.g : 255, has_roughness ? pixel.b : 255, 255};
        }
    }

    /// The joint that a node hangs at, if there is one
    [[nodiscard]] const cgltf_node* jointAbove(const cgltf_node& node) const {
        const auto is_joint = [](const cgltf_node* n) { return [n](const Skeleton& skeleton) { return skeleton.has(n); }; };
        const auto* ret = node.parent;
        while (ret != nullptr && std::ranges::none_of(skeletons_, is_joint(ret))) {
            ret = ret->parent;
        }
        return ret;
    }

    /// What the settings hang at a mesh
    [[nodiscard]] std::vector<MeshInfo::Socket> socketsOf(const Skeleton* skeleton) const {
        std::vector<MeshInfo::Socket> ret;
        for (const auto& [name, socket] : settings_.sockets) {
            const bool is_free = socket.joint.empty();
            const auto joint = is_free || skeleton == nullptr ? NONE : skeleton->find(socket.joint);
            if (is_free || joint != NONE) {
                const Transform in_file{.position = socket.position, .rotation = fromEuler(socket.rotation), .scale = vec3f{socket.scale}};
                // What is put there has the axes of the engine already. The joints still have their own, but the model has not.
                const auto from_engine = in_file.matrix() * glm::transpose(TO_ENGINE);
                ret.push_back({.name = name, .joint = joint, .transform = decompose(is_free ? TO_ENGINE * from_engine : from_engine)});
            }
        }
        return ret;
    }

    [[nodiscard]] Done checkSockets(const std::vector<std::string>& used) const {
        std::vector<std::string> joints;
        for (const auto& skeleton : skeletons_) {
            for (const auto& joint : std::span{skeleton.info.joints}.subspan(1)) {
                if (!std::ranges::contains(joints, joint.name)) {
                    joints.push_back(joint.name);
                }
            }
        }
        for (const auto& [name, socket] : settings_.sockets) {
            if (!socket.joint.empty() && !std::ranges::contains(joints, socket.joint)) {
                return std::unexpected(settings_.mistake({"sockets", name, "joint"}, thereIsNo("joint", socket.joint, joints)));
            }
            if (!std::ranges::contains(used, name)) {
                return std::unexpected(settings_.mistake({"sockets", name}, "there is no mesh in this file that could have it"));
            }
        }
        return {};
    }

    Done addMeshes() {
        std::vector<std::string> sockets;  // All that a mesh has
        for (const auto* const node : gltf_.nodes()) {
            if (node->mesh == nullptr) {
                continue;
            }
            const auto name = nameOr(node->name, nameOr(node->mesh->name, "Mesh").c_str());
            if (std::ranges::any_of(std::span{node->mesh->primitives, node->mesh->primitives_count}, [](const auto& p) { return p.targets_count > 0; })) {
                MLE_W("{}: the mesh \"{}\" has morph targets, which are left out", gltf_.name(), name);
            }
            const auto [corners, vertices] = amountOf(*node->mesh);
            if (!take(corners_left_, corners)) {
                return fail("all meshes together have too many triangles, only four million are possible");
            }
            if (!take(vertices_left_, vertices)) {
                return fail("too many primitives share long lists of vertices");
            }
            const auto* const skeleton = node->skin != nullptr ? &skeletons_[cgltf_skin_index(gltf_.get(), node->skin)] : nullptr;
            if (const auto* const joint = skeleton == nullptr ? jointAbove(*node) : nullptr) {
                MLE_W("{}: the mesh \"{}\" hangs at the joint \"{}\", but does not move with it, because it has no skin", gltf_.name(), name,
                      nameOr(joint->name, ""));
            }
            auto mesh_r = cookMesh(gltf_, *node, skeleton, materials_, options_, moved_left_);
            if (!mesh_r) {
                return fail(fmt::format("the mesh \"{}\": {}", name, mesh_r.error()));
            }
            if (!*mesh_r) {
                MLE_W("{}: the mesh \"{}\" has no triangles, so it is left out", gltf_.name(), name);
                continue;
            }
            auto& [info, data] = **mesh_r;
            moved_left_ -= usize{info.vertices} * (skeleton != nullptr ? skeleton->poses.size() : 1);
            if (info.triangles() > options_.triangles) {
                MLE_W("{}: the mesh \"{}\" still has {} triangles, although {} are the limit", gltf_.name(), name, info.triangles(), options_.triangles);
            }
            info.sockets = socketsOf(skeleton);
            std::ranges::transform(info.sockets, std::back_inserter(sockets), &MeshInfo::Socket::name);
            out_.add(name, std::move(info), std::move(data));
        }
        return checkSockets(sockets);
    }

    Gltf gltf_;
    const FileSettings& settings_;
    const Options& options_;
    Quality quality_;
    const ReadFn& read_;
    Builder& out_;

    std::vector<Skeleton> skeletons_;  // For each skin of the file
    std::vector<u32> materials_;       // Their parts
    std::map<std::tuple<TextureUse, bool, const cgltf_image*, const cgltf_image*>, u32> textures_;

    // What everything in a file may have together. In a small one, a clip can have any length, and the same data can be there many times.
    usize poses_left_ = 8'000'000;  // Of single nodes
    usize keys_left_ = 32'000'000;
    usize corners_left_ = 12'000'000;
    usize vertices_left_ = 200'000'000;  // To read
    usize moved_left_ = 1'000'000'000;   // Vertices in all poses
    usize pixels_left_ = usize{1} << 29U;
};
}  // namespace

std::expected<void, std::string> cookModel(const std::string& name, Bytes bytes, const FileSettings& settings, const Options& options, Quality quality,
                                           const ReadFn& read, Builder& out) {
    auto gltf_r = Gltf::load(name, std::move(bytes), read);
    if (!gltf_r) {
        return std::unexpected(fmt::format("{}: {}", name, gltf_r.error()));
    }
    return Model{std::move(*gltf_r), settings, options, quality, read, out}.run();
}
}  // namespace mle::cook
