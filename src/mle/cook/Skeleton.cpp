#include "Skeleton.h"

#include <algorithm>
#include <functional>
#include <ranges>
#include <string_view>
#include <unordered_map>

#include "Builder.h"
#include "mle/utils/Archive.h"
#include "mle/utils/Hash.h"

namespace mle::cook {
std::expected<Skeleton, std::string> Skeleton::make(const cgltf_skin& skin) {
    const std::span joints{skin.joints, skin.joints_count};
    const auto* const name = skin.name != nullptr ? skin.name : "";
    if (joints.empty() || joints.size() >= SkeletonInfo::MAX_JOINTS) {
        return std::unexpected(
            fmt::format("the skeleton \"{}\" has {} joints, but between 1 and {} are possible", name, joints.size(), SkeletonInfo::MAX_JOINTS - 1));
    }
    std::unordered_map<const cgltf_node*, usize> number_of;
    std::vector<std::string> names;
    for (const auto* const joint : joints) {
        names.push_back(joint->name != nullptr ? joint->name : fmt::format("joint {}", names.size() + 1));
        if (!number_of.emplace(joint, names.size() - 1).second) {
            return std::unexpected(fmt::format("the skeleton \"{}\" has the joint \"{}\" twice", name, names.back()));
        }
    }

    // For each joint the way from its parent, or from the top of the file
    std::vector<std::vector<const cgltf_node*>> ways(joints.size());
    std::vector<std::vector<usize>> children(joints.size());
    std::vector<usize> tops;
    for (usize i = 0; i < joints.size(); ++i) {
        const auto* node = joints[i];
        do {
            ways[i].push_back(node);
            node = node->parent;
        } while (node != nullptr && !number_of.contains(node));
        std::ranges::reverse(ways[i]);
        (node != nullptr ? children[number_of.at(node)] : tops).push_back(i);
    }

    // The first joint of the engine is everything that all of them have above them.
    Skeleton ret;
    auto& root = ret.nodes.emplace_back(ways[tops[0]].begin(), ways[tops[0]].end() - 1);
    for (const usize top : tops) {
        const auto same = std::ranges::mismatch(root, std::span{ways[top]}.first(ways[top].size() - 1));
        root.erase(same.in1, root.end());
    }
    for (const usize top : tops) {
        ways[top].erase(ways[top].begin(), ways[top].begin() + as<isize>(root.size()));
    }
    ret.info.joints.emplace_back();

    // Sorted by name, so that the same joints have the same order in every file.
    ret.joint_of.resize(joints.size());
    std::vector<std::pair<usize, u32>> todo;  // Joints of the skin with the number of their parent. The last one is the next.
    const auto add = [&](std::vector<usize>& siblings, u32 parent) {
        std::ranges::sort(siblings, std::ranges::greater{}, [&](usize i) { return std::pair{std::string_view{names[i]}, i}; });
        std::ranges::for_each(siblings, [&](usize i) { todo.emplace_back(i, parent); });
    };
    add(tops, 0);
    while (!todo.empty()) {
        const auto [i, parent] = todo.back();
        todo.pop_back();
        const auto number = as<u32>(ret.info.joints.size());
        ret.joint_of[i] = as<u8>(number);
        ret.info.joints.push_back({.name = names[i], .parent = parent});
        ret.nodes.push_back(std::move(ways[i]));
        add(children[i], number);
    }
    Writer tree;
    tree(ret.info.joints);
    ret.info.joints_hash = hash64(tree.bytes());

    ret.pose(&Gltf::transformOf, ret.rest);
    for (usize i = 0; i < ret.rest.size(); ++i) {
        ret.info.joints[i].rest = ret.rest[i];
    }
    constexpr Matrix NOTHING{vec4f{1.0F, 0.0F, 0.0F, 0.0F}, vec4f{0.0F, 1.0F, 0.0F, 0.0F}, vec4f{0.0F, 0.0F, 1.0F, 0.0F}};
    ret.inverse_bind.resize(ret.info.joints.size(), NOTHING);
    const auto matrices = Gltf::values<mat4f>(skin.inverse_bind_matrices);
    if (skin.inverse_bind_matrices != nullptr && matrices.size() < joints.size()) {
        return std::unexpected(fmt::format("the skeleton \"{}\" is damaged", name));
    }
    for (usize i = 0; i < matrices.size() && i < joints.size(); ++i) {
        for (glm::length_t row = 0; row < 3; ++row) {
            ret.inverse_bind[ret.joint_of[i]].at(as<usize>(row)) = {matrices[i][0][row], matrices[i][1][row], matrices[i][2][row], matrices[i][3][row]};
        }
    }
    ret.addPose(ret.rest);
    return ret;
}

usize Skeleton::countNodes() const {
    usize ret = 0;
    std::ranges::for_each(nodes, [&](const auto& way) { ret += way.size() + 1; });
    return ret;
}

bool Skeleton::has(const cgltf_node* joint) const {
    return std::ranges::any_of(nodes | std::views::drop(1), [&](const auto& way) { return way.back() == joint; });
}

u32 Skeleton::find(std::string_view joint) const {
    const auto it = std::ranges::find(info.joints, joint, &SkeletonInfo::Joint::name);
    return it != info.joints.end() ? as<u32>(it - info.joints.begin()) : NONE;
}

std::vector<mat4f> Skeleton::toModel(std::span<const Transform> pose) const {
    std::vector<mat4f> ret(pose.size());
    for (usize i = 0; i < pose.size(); ++i) {
        ret[i] = i == 0 ? pose[i].matrix() : ret[info.joints[i].parent] * pose[i].matrix();
    }
    return ret;
}

void Skeleton::addPose(std::span<const Transform> pose) {
    const auto to_model = toModel(pose);
    auto& matrices = poses.emplace_back(pose.size());
    for (usize i = 0; i < pose.size(); ++i) {
        const auto& m = to_model[i];
        const auto& bind = inverse_bind[i];
        for (glm::length_t row = 0; row < 3; ++row) {
            matrices[i].at(as<usize>(row)) = (bind[0] * m[0][row]) + (bind[1] * m[1][row]) + (bind[2] * m[2][row]) + vec4f{0.0F, 0.0F, 0.0F, m[3][row]};
        }
    }
}

f32 Skeleton::size() const {
    auto box = AABB::empty();
    for (const auto& joint : toModel(rest) | std::views::drop(1)) {
        box.expand(vec3f{joint[3]});
    }
    // Joints that are all in one place do not tell it. There are only a few of them then, so rather too exact clips cost nothing.
    constexpr f32 SMALL = 0.01F;
    const f32 size = glm::length(box.size());
    return size > 0.0F ? size : SMALL;
}

Bytes Skeleton::data() const {
    Bytes ret;
    append(ret, inverse_bind);
    return ret;
}
}  // namespace mle::cook
