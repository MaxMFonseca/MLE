#include "Describe.h"

#include <spdlog/fmt/ranges.h>

#include <algorithm>
#include <iterator>
#include <ranges>
#include <span>
#include <variant>
#include <vector>

#include "mle/utils/String.h"

namespace mle::cook {
namespace {
/// Fills in what stands behind the name of a part, and more lines when there is much to say.
class Describer final {
  public:
    explicit Describer(const File& file) :
        parts_(file.parts()) {}

    std::string operator()(const MeshInfo& info) const {
        std::vector<u32> triangles(info.errors.size());
        for (usize lod = 0; lod < triangles.size(); ++lod) {
            triangles[lod] = info.triangles(lod);
        }
        auto ret = fmt::format("{} triangles, {} vertices, size {}", fmt::join(triangles, " / "), info.vertices, info.box.size());
        ret += info.skeleton != NONE ? fmt::format(", skeleton {}", parts_[info.skeleton].name) : "";
        std::vector<std::string> materials;
        std::ranges::transform(info.submeshes, std::back_inserter(materials),
                               [&](const auto& submesh) { return submesh.material != NONE ? parts_[submesh.material].name : "none"; });
        ret += fmt::format(", materials {}", fmt::join(materials, ", "));
        for (const auto& [name, joint, transform] : info.sockets) {
            const auto at = joint != NONE ? std::get<SkeletonInfo>(parts_[info.skeleton].info).joints[joint].name : fmt::format("{}", transform.position);
            ret += fmt::format("\n{:12}socket {} at {}", "", name, at);
        }
        return ret;
    }
    std::string operator()(const SkeletonInfo& info) const {
        std::vector<std::string> joints;
        std::ranges::transform(info.joints | std::views::drop(1), std::back_inserter(joints), &SkeletonInfo::Joint::name);
        return fmt::format("{} joints: {}", joints.size(), fmt::join(joints, ", "));
    }
    std::string operator()(const ClipInfo& info) const {
        auto ret = fmt::format("{:.3f} s, {} frames, {}, skeleton {}", info.duration, info.frames, info.loop ? "loops" : "once", parts_[info.skeleton].name);
        for (const auto& event : info.events) {
            ret += fmt::format("\n{:12}event {} at {:.3f} s", "", event.name, event.time);
        }
        return ret;
    }
    std::string operator()(const TextureInfo& info) const {
        return fmt::format("{} x {}, {}, {} mips{}", info.width, info.height, info.format, info.mips, info.premultiplied ? ", premultiplied" : "");
    }
    std::string operator()(const MaterialInfo& info) const {
        auto ret = fmt::format("color {}, metallic {}, roughness {}, {}{}", info.base_color, info.metallic, info.roughness, toLower(enumName(info.alpha)),
                               info.double_sided ? ", both sides" : "");
        ret += info.emissive != vec3f{0.0F} ? fmt::format(", emissive {}", info.emissive) : "";
        for (const u32 texture : {info.base_color_texture, info.emissive_texture, info.normal_texture, info.orm_texture}) {
            ret += texture != NONE ? fmt::format(", {}", parts_[texture].name) : "";
        }
        return ret;
    }

  private:
    std::span<const Part> parts_;
};
}  // namespace

std::string describe(const File& file) {
    std::vector<std::string> names;
    for (const auto& source : file.sources()) {
        if (source.hash != 0) {  // Or it was not there.
            names.push_back(source.name);
        }
    }
    auto ret = fmt::format("{}, {}, made of {}\n", bytesToString(file.size()), toLower(enumName(file.quality())), fmt::join(names, ", "));
    for (const auto& part : file.parts()) {
        const auto size = part.size > 0 ? fmt::format("{}, ", bytesToString(part.size)) : "";  // A material has only facts.
        ret += fmt::format("  {:<9} {}: {}{}{}\n", toLower(enumName(part.kind())), part.name, size, std::visit(Describer{file}, part.info),
                           part.isShared() ? fmt::format(", in {}", part.sharedName()) : "");
    }
    return ret;
}
}  // namespace mle::cook
