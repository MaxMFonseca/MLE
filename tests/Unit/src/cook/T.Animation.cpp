#include <cmath>
#include <numeric>
#include <optional>
#include <random>
#include <ranges>
#include <tuple>

#include "Glb.h"
#include "World.h"

namespace {
using cook::ClipInfo;
using cook::MeshInfo;
using cook::SkeletonInfo;
using cook::Transform;

struct Random {
    std::mt19937 engine{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    f32 operator()(f32 min, f32 max) { return min + ((max - min) * as<f32>(engine() % 65'536U) / 65'535.0F); }
};

/// An animation of one value of a node, by the words of the specification
struct Curve {
    std::string path;           // translation, rotation or scale
    std::string interpolation;  // LINEAR, STEP or CUBICSPLINE
    std::vector<f32> times;
    std::vector<vec4f> values;

    [[nodiscard]] vec4f at(f32 time) const {
        const bool is_cubic = interpolation == "CUBICSPLINE";
        const auto value = [&](usize i) { return is_cubic ? values[(i * 3) + 1] : values[i]; };
        usize i = 0;
        while (i + 1 < times.size() && times[i + 1] <= time) {
            ++i;
        }
        if (time <= times[0] || i + 1 == times.size() || interpolation == "STEP") {
            return value(i);
        }
        const f32 length = times[i + 1] - times[i];
        const f32 t = (time - times[i]) / length;
        if (is_cubic) {
            const f32 t2 = t * t;
            const f32 t3 = t2 * t;
            return ((2 * t3 - 3 * t2 + 1) * value(i)) + (length * (t3 - 2 * t2 + t) * values[(i * 3) + 2]) + ((-2 * t3 + 3 * t2) * value(i + 1)) +
                   (length * (t3 - t2) * values[(i + 1) * 3]);
        }
        if (path != "rotation") {
            return glm::mix(value(i), value(i + 1), t);
        }
        const f32 dot = glm::dot(value(i), value(i + 1));
        const f32 angle = std::acos(std::min(std::abs(dot), 1.0F));
        if (angle < 1e-3F) {
            return value(i);
        }
        return ((std::sin(angle * (1.0F - t)) * value(i)) + (std::sin(angle * t) * (dot < 0.0F ? -1.0F : 1.0F) * value(i + 1))) / std::sin(angle);
    }
};

struct Node {
    std::string name;
    int parent = -1;
    Transform rest{};
    bool has_matrix = false;  // Instead of a position, a rotation and a scale
    std::vector<Curve> curves{};
};

/// A tree of nodes, as a file has it and as it moves. Parents come first.
struct Tree {
    std::vector<Node> nodes;

    /// From each node to the model, at rest when there is no time
    [[nodiscard]] std::vector<mat4f> pose(std::optional<f32> time = std::nullopt) const {
        std::vector<mat4f> ret;
        for (const auto& node : nodes) {
            auto own = node.rest;
            for (usize i = 0; time && i < node.curves.size(); ++i) {
                const auto v = node.curves[i].at(*time);
                if (node.curves[i].path == "rotation") {
                    own.rotation = glm::normalize(quat{v.w, v.x, v.y, v.z});
                } else {
                    (node.curves[i].path == "scale" ? own.scale : own.position) = vec3f{v};
                }
            }
            const auto m = glm::translate(mat4f{1.0F}, own.position) * glm::mat4_cast(own.rotation) * glm::scale(mat4f{1.0F}, own.scale);
            ret.push_back(node.parent >= 0 ? ret[as<usize>(node.parent)] * m : m);
        }
        return ret;
    }

    /// Gives a node some keys for each value, on frames of its own. A second has 24.
    void animate(int node, const std::string& interpolation, Random& random, int begin, int end) {
        const auto add = [&](const std::string& path, auto&& value) {
            Curve curve{.path = path, .interpolation = interpolation, .times = {}, .values = {}};
            const bool is_cubic = interpolation == "CUBICSPLINE";
            const int distance = is_cubic ? 12 : 3;  // Between two keys. Curves are round, so they need fewer ones.
            for (int frame = begin; frame + distance <= end; frame += as<int>(random(1, 3) * as<f32>(distance))) {
                curve.times.push_back(as<f32>(frame) / 24.0F);
            }
            curve.times.push_back(as<f32>(end) / 24.0F);
            for (usize i = 0; i < curve.times.size(); ++i) {
                const auto slope = [&] { return vec4f{random(-1, 1), random(-1, 1), random(-1, 1), 0.0F} * (path == "translation" ? 0.2F : 1.0F); };
                if (is_cubic) {
                    curve.values.insert(curve.values.end(), {slope(), value(), slope()});
                } else {
                    curve.values.push_back(value());
                }
            }
            nodes[as<usize>(node)].curves.push_back(std::move(curve));
        };
        const auto rest = nodes[as<usize>(node)].rest;
        add("translation", [&] { return vec4f{rest.position + vec3f{random(-0.1F, 0.1F), random(-0.1F, 0.1F), random(-0.1F, 0.1F)}, 0.0F}; });
        add("rotation", [&] {
            const auto q = glm::angleAxis(random(-0.8F, 0.8F), glm::normalize(vec3f{random(-1, 1), random(-1, 1), 0.5F})) * rest.rotation;
            // Both are the same rotation, but a cubic curve goes from one to the other.
            return vec4f{q.x, q.y, q.z, q.w} * (random(0, 1) < 0.5F && interpolation != "CUBICSPLINE" ? -1.0F : 1.0F);
        });
        add("scale", [&] { return vec4f{rest.scale * random(0.8F, 1.2F), 0.0F}; });
    }

    void addTo(Glb& glb, const std::string& clip) const {
        std::vector<std::string> channels;
        std::vector<std::string> samplers;
        for (usize i = 0; i < nodes.size(); ++i) {
            const auto& [name, parent, rest, has_matrix, curves] = nodes[i];
            std::vector<usize> children;
            for (usize k = 0; k < nodes.size(); ++k) {
                if (nodes[k].parent == as<int>(i)) {
                    children.push_back(k);
                }
            }
            const auto& [p, r, s] = rest;
            const auto matrix = rest.matrix();
            const auto place = has_matrix ? fmt::format(R"("matrix":[{}])", fmt::join(std::span{&matrix[0][0], 16}, ","))
                                          : fmt::format(R"("translation":[{},{},{}],"rotation":[{},{},{},{}],"scale":[{},{},{}])", p.x, p.y, p.z, r.x, r.y, r.z,
                                                        r.w, s.x, s.y, s.z);
            glb.addNode(fmt::format(R"("name":"{}",{}{})", name, place, children.empty() ? "" : fmt::format(R"(,"children":[{}])", fmt::join(children, ","))));
            for (const auto& curve : curves) {
                int output = 0;
                if (curve.path == "rotation") {
                    output = glb.addValues(curve.values);
                } else {
                    output = glb.addValues(std::vector<vec3f>{curve.values.begin(), curve.values.end()});
                }
                channels.push_back(fmt::format(R"({{"sampler":{},"target":{{"node":{},"path":"{}"}}}})", samplers.size(), i, curve.path));
                samplers.push_back(fmt::format(R"({{"input":{},"output":{},"interpolation":"{}"}})", glb.addValues(curve.times), output, curve.interpolation));
            }
        }
        if (!channels.empty()) {
            glb.add("animations", fmt::format(R"("name":"{}","channels":[{}],"samplers":[{}])", clip, fmt::join(channels, ","), fmt::join(samplers, ",")));
        }
    }
};

/// From each joint of a cooked skeleton to the model in the axes of the file, at rest or at some time of a clip
std::vector<mat4f> poseOf(const Cooked& cooked, std::string_view skeleton, const Transform* pose) {
    std::vector<mat4f> ret;
    for (const auto& joint : cooked.info<SkeletonInfo>(skeleton).joints) {
        const auto own = pose[ret.size()].matrix();
        ret.push_back((joint.parent == cook::NONE ? TO_FILE : ret[joint.parent]) * own);
    }
    return ret;
}
std::vector<mat4f> poseOf(const Cooked& cooked, std::string_view skeleton, std::string_view clip, f32 time) {
    const auto& info = cooked.info<ClipInfo>(clip);
    std::vector<Transform> pose(info.joints);
    info.sample(cooked.data<ClipInfo>(clip), time, pose);
    return poseOf(cooked, skeleton, pose.data());
}

int numberOf(const SkeletonInfo& skeleton, std::string_view joint) {
    return as<int>(std::ranges::find(skeleton.joints, joint, &SkeletonInfo::Joint::name) - skeleton.joints.begin());
}

/// Something with an arm, below a node with a scale and a turned axis as exporters write it
Tree arm() {
    const auto turn = [](f32 x, f32 y, f32 z) { return glm::normalize(quat{1.0F, x, y, z}); };
    return {.nodes = {
                {.name = "Exporter", .rest = {.rotation = turn(-1, 0, 0), .scale = vec3f{0.01F}}, .has_matrix = true},
                {.name = "Hips", .parent = 0, .rest = {.position = {0, 0, 100}, .rotation = turn(0.1F, 0.2F, 0)}},
                {.name = "Spine", .parent = 1, .rest = {.position = {0, 0, 50}, .rotation = turn(0, 0.3F, 0)}},
                {.name = "Leg", .parent = 1, .rest = {.position = {20, 0, -10}, .rotation = turn(0, 0, 1)}},
                {.name = "Arm", .parent = 2, .rest = {.position = {30, 5, 20}, .scale = vec3f{1.5F}}},
            }};
}

/// The second thing in the same file: in a mirror, with a node between two joints
Tree cape() {
    return {.nodes = {
                {.name = "Mirror", .rest = {.position = {5, 0, 0}, .scale = {-2, 2, 2}}},
                {.name = "Collar", .parent = 0, .rest = {.position = {0, 1, 0}, .rotation = glm::normalize(quat{1.0F, 0.5F, 0, 0})}},
                {.name = "Between", .parent = 1, .rest = {.position = {0, -0.5F, 0}, .rotation = glm::normalize(quat{1.0F, 0, 0, 0.3F})}},
                {.name = "Hem", .parent = 2, .rest = {.position = {0, -0.5F, 0.1F}}},
            }};
}

/// Points around the joints of a tree, each hanging at some of them
struct Skinned {
    std::vector<int> joints;  // Nodes of the tree, in the order of the skin
    std::vector<mat4f> inverse_bind;
    std::vector<vec3f> positions;
    std::vector<std::array<vec4<u16>, 2>> joints_of;
    std::vector<std::array<vec4f, 2>> weights_of;

    Skinned(const Tree& tree, std::vector<int> joints_in_file, Random& random) :
        joints(std::move(joints_in_file)) {
        // The mesh has a size and an orientation of its own.
        const auto mesh_to_model = glm::rotate(glm::scale(mat4f{1.0F}, vec3f{0.1F}), 0.4F, {0, 1, 0});
        const auto rest = tree.pose();
        std::ranges::transform(joints, std::back_inserter(inverse_bind), [&](int joint) { return glm::inverse(rest[as<usize>(joint)]) * mesh_to_model; });
        for (int i = 0; i < 60; ++i) {
            const vec3f near{rest[as<usize>(joints[as<usize>(i) % joints.size()])][3]};
            const vec3f around{random(-0.3F, 0.3F), random(-0.3F, 0.3F), random(-0.3F, 0.3F)};
            positions.emplace_back(glm::inverse(mesh_to_model) * vec4f{near + around, 1.0F});
            auto& j = joints_of.emplace_back();
            auto& w = weights_of.emplace_back();
            f32 sum = 0.0F;
            for (glm::length_t k = 0; k < 6; ++k) {  // Two of them are too many, but so weak that nobody misses them.
                j.at(as<usize>(k / 4))[k % 4] = as<u16>(random.engine() % joints.size());
                sum += w.at(as<usize>(k / 4))[k % 4] = k < 4 ? random(0.1F, 1.0F) : 0.0003F;
            }
            w[0] /= sum;
            w[1] /= sum;
        }
    }

    void addTo(Glb& glb, const std::string& name, const std::string& node_members) const {
        std::vector<vec4<u16>> j0;
        std::vector<vec4<u16>> j1;
        std::vector<vec4f> w0;
        std::vector<vec4f> w1;
        for (usize i = 0; i < positions.size(); ++i) {
            j0.push_back(joints_of[i][0]);
            j1.push_back(joints_of[i][1]);
            w0.push_back(weights_of[i][0]);
            w1.push_back(weights_of[i][1]);
        }
        const int skin =
            glb.add("skins", fmt::format(R"("name":"{}","joints":[{}],"inverseBindMatrices":{})", name, fmt::join(joints, ","), glb.addValues(inverse_bind)));
        const int mesh = glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(positions)},
                                                      {"JOINTS_0", glb.addValues(j0)},
                                                      {"WEIGHTS_0", glb.addValues(w0)},
                                                      {"JOINTS_1", glb.addValues(j1)},
                                                      {"WEIGHTS_1", glb.addValues(w1)}})});
        glb.addNode(fmt::format(R"("name":"{}","mesh":{},"skin":{}{})", name, mesh, skin, node_members));
    }

    /// Where the points are, by the words of the specification
    [[nodiscard]] std::vector<vec3f> places(const std::vector<mat4f>& pose) const {
        std::vector<mat4f> matrices(joints.size());
        std::ranges::transform(joints, inverse_bind, matrices.begin(), [&](int joint, const mat4f& bind) { return pose[as<usize>(joint)] * bind; });
        std::vector<vec3f> ret;
        for (usize i = 0; i < positions.size(); ++i) {
            vec4f place{0.0F};
            for (glm::length_t k = 0; k < 8; ++k) {
                place += matrices[joints_of[i].at(as<usize>(k / 4))[k % 4]] * vec4f{positions[i], 1.0F} * weights_of[i].at(as<usize>(k / 4))[k % 4];
            }
            ret.emplace_back(place);
        }
        return ret;
    }
};

/// The same from a cooked file. A mesh with a skin has the points as they are in the file, in another order.
std::vector<vec3f> placesOf(const Cooked& cooked, std::string_view name, const std::vector<vec3f>& points, const std::vector<mat4f>& pose) {
    const auto mesh = cooked.data<MeshInfo>(name);
    const auto inverse_bind = cooked.data<SkeletonInfo>(name).inverse_bind;
    std::vector<vec3f> ret;
    for (const vec3f point : points) {
        const vec4f p{point, 1.0F};
        const auto v = as<usize>(std::ranges::find(mesh.positions, point) - mesh.positions.begin());
        const auto& [joints, weights] = mesh.skin[v];
        vec4f place{0.0F};
        for (glm::length_t k = 0; k < 4; ++k) {
            const auto& [x, y, z] = inverse_bind[joints[k]];
            place += pose[joints[k]] * vec4f{glm::dot(x, p), glm::dot(y, p), glm::dot(z, p), 1.0F} * (as<f32>(weights[k]) / 255.0F);
        }
        ret.emplace_back(place);
    }
    return ret;
}
}  // namespace

/// Two skins, a matrix, a mirror, nodes between the joints, a node of the mesh that does not count, and one clip for both
TEST(CookAnimation, TheSkinIsWhereItIsInTheFile) {
    Random random;
    auto one = arm();
    auto two = cape();
    for (int node = 1; node < 5; ++node) {
        one.animate(node, "LINEAR", random, 0, 40);
    }
    for (int node = 1; node < 4; ++node) {
        two.animate(node, "LINEAR", random, 5, 60);
    }
    // Both trees in one file
    Tree both = one;
    for (auto node : two.nodes) {
        node.parent += node.parent >= 0 ? as<int>(one.nodes.size()) : 0;
        both.nodes.push_back(node);
    }
    const Skinned arm_skin{both, {4, 1, 3, 2}, random};
    const Skinned cape_skin{both, {8, 6}, random};
    Glb glb;
    both.addTo(glb, "Move");
    arm_skin.addTo(glb, "Arm", R"(,"translation":[100,0,0])");
    cape_skin.addTo(glb, "Cape", "");
    const Cooked cooked{glb};

    EXPECT_EQ(cooked.info<ClipInfo>("Move").skeleton, cooked.info<MeshInfo>("Arm").skeleton);
    EXPECT_EQ(cooked.info<ClipInfo>("Move.2").skeleton, cooked.info<MeshInfo>("Cape").skeleton);
    for (const auto& [name, clip, skin] : {std::tuple{"Arm", "Move", &arm_skin}, {"Cape", "Move.2", &cape_skin}}) {
        const auto& info = cooked.info<MeshInfo>(name);
        const auto box = info.box.transformed(TO_FILE);
        const f32 size = glm::length(box.size());
        ASSERT_EQ(info.vertices, skin->positions.size());
        const auto unposed = AABB::fromPoints(cooked.data<MeshInfo>(name).positions);
        EXPECT_EQ(info.unposed.min(), unposed.min());
        EXPECT_EQ(info.unposed.max(), unposed.max());
        std::vector<Transform> rest;
        std::ranges::transform(cooked.info<SkeletonInfo>(name).joints, std::back_inserter(rest), &SkeletonInfo::Joint::rest);
        EXPECT_TRUE(
            std::ranges::all_of(cooked.data<MeshInfo>(name).skin, [](const auto& s) { return s.weights.x + s.weights.y + s.weights.z + s.weights.w == 255; }));
        for (int i = 0; i < 200; ++i) {
            const bool is_rest = i == 0;
            const f32 time = random(0.0F, cooked.info<ClipInfo>(clip).duration);
            const auto pose = is_rest ? poseOf(cooked, name, rest.data()) : poseOf(cooked, name, clip, time);
            const auto actual = placesOf(cooked, name, skin->positions, pose);
            const auto expected = skin->places(is_rest ? both.pose() : both.pose(time));
            for (usize point = 0; point < expected.size(); ++point) {
                const auto place = expected[point];
                EXPECT_LT(glm::distance(actual[point], place), 0.006F * size) << name << " " << point << " at " << time;
                EXPECT_LT(glm::distance(glm::clamp(place, box.min(), box.max()), place), 0.006F * size) << "The box holds everything";
                EXPECT_LT(glm::distance(place, inFile(info.sphere.center())), info.sphere.radius() + (0.006F * size));
            }
        }
    }
}

/// A statue, and the same with a skeleton, a clip and something in its hand. In a glTF file up is y, the front is z and the left side is x. In
/// the engine they are z, -y and x.
TEST(CookAnimation, ModelsStandUpAndLookAlongMinusY) {
    constexpr vec3f UP{0, 0, 1};
    constexpr vec3f FRONT{0, -1, 0};
    constexpr vec3f LEFT{1, 0, 0};
    const auto figure = [](Glb& glb) {
        return std::vector<std::pair<std::string, int>>{{"POSITION", glb.addValues(std::vector<vec3f>{{0, 1, 0}, {0, 0, 1}, {1, 0, 0}})},
                                                        {"NORMAL", glb.addValues(std::vector<vec3f>{{0, 1, 0}, {0, 0, 1}, {1, 0, 0}})}};
    };
    const auto expect_near = [](vec3f actual, vec3f expected) { EXPECT_LT(glm::distance(actual, expected), 1e-3F) << fmt::format("{} {}", actual, expected); };
    // Its corners have no fixed order.
    const auto corner = [](const Cooked& cooked, vec3f in_file) {
        const auto& positions = cooked.data<MeshInfo>().positions;
        return as<usize>(std::ranges::find(positions, in_file) - positions.begin());
    };

    Glb statue;
    statue.addMesh({Glb::primitive(figure(statue))});
    statue.addNode(R"("mesh":0,"translation":[0,5,0])");
    Sources sources{.files = {{"model.glb", statue.bytes()}}};
    sources.write("model.glb.lua", "return { sockets = { tip = { position = { 0, 6, 0 } } } }");
    const Cooked standing{sources.cook("model.glb")};
    const auto mesh = standing.data<MeshInfo>();
    ASSERT_EQ(mesh.positions.size(), 3U);
    for (const vec3f v : {UP, FRONT, LEFT}) {
        expect_near(cook::unpackDirection(mesh.attributes[corner(standing, v + (5.0F * UP))].normal), v);
    }
    expect_near(standing.info<MeshInfo>().box.max(), {1, 0, 6});
    ASSERT_EQ(standing.info<MeshInfo>().sockets.size(), 1U);
    const auto& tip = standing.info<MeshInfo>().sockets[0];
    EXPECT_EQ(tip.joint, cook::NONE);
    for (const vec3f v : {vec3f{0}, UP, FRONT, LEFT}) {
        expect_near(tip.transform.matrix() * vec4f{v, 1.0F}, v + (6.0F * UP));
    }

    // The hand goes up by 2, and half around the y axis of the file. Then the front of the figure is where its back was.
    Glb knight;
    auto attributes = figure(knight);
    attributes.emplace_back("JOINTS_0", knight.addValues(std::vector<vec4u8>(3, {0, 0, 0, 0})));
    attributes.emplace_back("WEIGHTS_0", knight.addValues(std::vector<vec4f>(3, {1, 0, 0, 0})));
    knight.addMesh({Glb::primitive(attributes)});
    Tree tree{.nodes = {{.name = "Hand"}}};
    tree.nodes[0].curves = {{.path = "translation", .interpolation = "LINEAR", .times = {0, 1}, .values = {{0, 0, 0, 0}, {0, 2, 0, 0}}},
                            {.path = "rotation", .interpolation = "LINEAR", .times = {0, 1}, .values = {{0, 0, 0, 1}, {0, 1, 0, 0}}}};
    tree.addTo(knight, "Turn");
    knight.add("skins", R"("joints":[0])");
    knight.addNode(R"("mesh":0,"skin":0)");
    sources.files["model.glb"] = knight.bytes();
    sources.write("model.glb.lua", "return { sockets = { grip = { joint = \"Hand\", position = { 0, 0, 3 } } } }");
    const Cooked moving{sources.cook("model.glb")};
    const auto& clip = moving.info<ClipInfo>();
    const auto place = [&](const std::vector<Transform>& pose, vec3f in_file) {
        const auto data = moving.data<MeshInfo>();
        const usize v = corner(moving, in_file);
        const usize joint = data.skin[v].joints.x;
        const auto& bind = moving.data<SkeletonInfo>().inverse_bind[joint];
        const vec4f p{data.positions[v], 1.0F};
        return vec3f{pose[0].matrix() * pose[joint].matrix() * vec4f{glm::dot(bind[0], p), glm::dot(bind[1], p), glm::dot(bind[2], p), 1.0F}};
    };
    std::vector<Transform> pose(2);
    clip.sample(moving.data<ClipInfo>(), 0.0F, pose);
    expect_near(place(pose, {0, 1, 0}), UP);
    expect_near(place(pose, {0, 0, 1}), FRONT);
    expect_near(place(pose, {1, 0, 0}), LEFT);
    const auto& grip = moving.info<MeshInfo>().sockets.at(0);
    ASSERT_EQ(grip.joint, 1U);
    const auto held = [&](vec3f v) { return vec3f{pose[0].matrix() * pose[1].matrix() * grip.transform.matrix() * vec4f{v, 1.0F}}; };
    for (const vec3f v : {vec3f{0}, UP, FRONT, LEFT}) {
        expect_near(held(v), v + (3.0F * FRONT));  // A sword from another file looks like the knight.
    }
    clip.sample(moving.data<ClipInfo>(), 1.0F, pose);
    expect_near(place(pose, {0, 1, 0}), 3.0F * UP);
    expect_near(place(pose, {0, 0, 1}), (2.0F * UP) - FRONT);
    expect_near(place(pose, {1, 0, 0}), (2.0F * UP) - LEFT);
    expect_near(held(FRONT), (2.0F * UP) - (4.0F * FRONT));
    expect_near(held(UP), (3.0F * UP) - (3.0F * FRONT));
    expect_near(moving.info<MeshInfo>().box.max(), {1, 1, 3});
}

TEST(CookAnimation, ClipsFollowTheCurves) {
    Random random;
    for (const std::string interpolation : {"LINEAR", "STEP", "CUBICSPLINE"}) {
        auto tree = arm();
        for (int node = 1; node < 5; ++node) {
            tree.animate(node, interpolation, random, 6, 48);
        }
        Glb glb;
        tree.addTo(glb, "Move");
        glb.add("skins", R"("name":"Arm","joints":[4,1,3,2])");
        const Cooked cooked{glb};
        const auto& clip = cooked.info<ClipInfo>("Move");
        EXPECT_EQ(clip.duration, 1.75F) << "From the first key to the last one";

        const auto& skeleton = cooked.info<SkeletonInfo>("Arm");
        auto box = AABB::empty();
        std::ranges::for_each(tree.pose() | std::views::drop(1), [&](const mat4f& joint) { box.expand(vec3f{joint[3]}); });
        const f32 size = glm::length(box.size());
        f32 worst = 0.0F;
        for (int i = 0; i < 200; ++i) {
            const f32 time = i < 2 ? as<f32>(i) * clip.duration : random(0.0F, clip.duration);
            const auto near_jump = [&](const Curve& curve) {
                return std::ranges::any_of(curve.times, [&](f32 key) { return std::abs(key - 0.25F - time) <= 1.0F / 119.0F; });
            };
            if (interpolation == "STEP" && std::ranges::any_of(tree.nodes, [&](const Node& node) { return std::ranges::any_of(node.curves, near_jump); })) {
                continue;
            }
            const auto pose = poseOf(cooked, "Arm", "Move", time);
            const auto expected = tree.pose(0.25F + time);
            for (usize node = 1; node < expected.size(); ++node) {
                const vec4f thing{size * 0.1F / glm::length(vec3f{expected[node][0]}), 0.0F, 0.0F, 1.0F};  // The joint holds it.
                const auto actual = pose[as<usize>(numberOf(skeleton, tree.nodes[node].name))] * thing;
                worst = std::max(worst, glm::distance(expected[node] * thing, actual) / size);
            }
        }
        EXPECT_LT(worst, 0.002F) << interpolation;
    }
}

/// A clip gets as many samples as it needs, also when nothing hangs at the joint and only its own axes show that it grows.
TEST(CookAnimation, SizesFollowTheCurvesToo) {
    const auto cook = [](const std::vector<f32>& times, const std::vector<f32>& sizes) {
        Tree tree{.nodes = {{.name = "Hand"}, {.name = "Spell", .parent = 0}}};
        auto& curve = tree.nodes[1].curves.emplace_back(Curve{.path = "scale", .interpolation = "LINEAR", .times = times, .values = {}});
        std::ranges::transform(sizes, std::back_inserter(curve.values), [](f32 size) { return vec4f{size}; });
        Glb glb;
        tree.addTo(glb, "Pulse");
        glb.add("skins", R"("name":"Arm","joints":[0,1])");
        return Cooked{glb};
    };
    constexpr f32 FRAME = 1.0F / 24.0F;
    const auto pulse = cook({0, FRAME, 1.5F * FRAME, 2 * FRAME}, {1, 1, 3, 1});
    EXPECT_NEAR(glm::length(poseOf(pulse, "Arm", "Pulse", 1.5F * FRAME).back()[0]), 3.0F, 0.6F);
    // Nobody sees whether something that is nearly gone has the double size, so these need no more samples than keys.
    const auto gone = cook({0, FRAME, 2 * FRAME, 3 * FRAME, 4 * FRAME}, {1, 0.1F, 0.0003F, 0.00001F, 0});
    EXPECT_EQ(gone.info<ClipInfo>().frames, 5U);
}

/// The sum of many small steps is not always the time of the last key.
TEST(CookAnimation, EndsWithTheLastKey) {
    for (const f32 begin : {0.0F, 0.1F, 1.7F}) {
        for (int frames = 1; frames < 100; ++frames) {
            const f32 end = begin + (as<f32>(frames) / 24.0F);
            Tree tree{.nodes = {{.name = "Hand"}}};
            tree.nodes[0].curves = {{.path = "translation", .interpolation = "STEP", .times = {begin, end}, .values = {{0, 0, 0, 0}, {1, 0, 0, 0}}}};
            Glb glb;
            tree.addTo(glb, "Jump");
            glb.add("skins", R"("name":"Arm","joints":[0])");
            const Cooked cooked{glb};
            EXPECT_NEAR(poseOf(cooked, "Arm", "Jump", cooked.info<ClipInfo>().duration).back()[3].x, 1.0F, 0.001F) << begin << ", " << frames;
        }
    }
}

/// With one joint, nobody knows how large the model is. This one is two centimeters large.
TEST(CookAnimation, SmallThingsAreExactToo) {
    Tree tree{.nodes = {{.name = "Bee"}}};
    tree.nodes[0].curves = {{.path = "translation", .interpolation = "LINEAR", .times = {}, .values = {}}};
    for (int i = 0; i <= 60; ++i) {
        tree.nodes[0].curves[0].times.push_back(as<f32>(i) / 60.0F);
        tree.nodes[0].curves[0].values.emplace_back(0.0025F * std::sin(as<f32>(i) * 0.5F));
    }
    Glb glb;
    tree.addTo(glb, "Fly");
    glb.add("skins", R"("name":"Bee","joints":[0])");
    const Cooked cooked{glb};
    for (int i = 0; i < 200; ++i) {
        const f32 time = as<f32>(i) / 200.0F;
        EXPECT_LT(glm::distance(poseOf(cooked, "Bee", "Fly", time).back()[3], tree.pose(time)[0][3]), 0.02F * 0.001F) << time;
    }
}

/// Then they can play the same clips.
TEST(CookAnimation, SkeletonsWithTheSameJointsHaveTheSameHash) {
    const auto cook = [](const Tree& tree, std::string_view joints) {
        Glb glb;
        tree.addTo(glb, "");
        glb.add("skins", fmt::format(R"("joints":[{}])", joints));
        return Cooked{glb};
    };
    const auto one = cook(arm(), "4,1,3,2");
    const auto& skeleton = one.info<SkeletonInfo>();
    std::vector<std::pair<std::string, u32>> tree;
    std::ranges::transform(skeleton.joints, std::back_inserter(tree), [](const auto& joint) { return std::pair{joint.name, joint.parent}; });
    EXPECT_EQ(tree, (std::vector<std::pair<std::string, u32>>{{"", cook::NONE}, {"Hips", 0}, {"Leg", 1}, {"Spine", 1}, {"Arm", 3}}));

    // Another order, another place, and nothing above them
    const Tree other{
        .nodes = {
            {.name = "Hips"}, {.name = "Spine", .parent = 0}, {.name = "Arm", .parent = 1}, {.name = "Leg", .parent = 0, .rest = {.position = {1, 2, 3}}}}};
    EXPECT_EQ(cook(other, "0,1,2,3").info<SkeletonInfo>().joints_hash, skeleton.joints_hash);
    auto changed = other;
    changed.nodes[3].parent = 1;
    EXPECT_NE(cook(changed, "0,1,2,3").info<SkeletonInfo>().joints_hash, skeleton.joints_hash) << "Another parent";
    changed = other;
    changed.nodes[3].name = "Foot";
    EXPECT_NE(cook(changed, "0,1,2,3").info<SkeletonInfo>().joints_hash, skeleton.joints_hash) << "Another name";
    EXPECT_NE(cook(other, "0,1,2").info<SkeletonInfo>().joints_hash, skeleton.joints_hash) << "One less";
}

TEST(CookAnimation, WhatNeverChangesIsStoredOnce) {
    auto tree = arm();
    const auto [x, y, z, w] = std::tuple{0.6F, 0.0F, 0.0F, 0.8F};
    tree.nodes[2].curves = {{.path = "rotation", .interpolation = "LINEAR", .times = {0, 1, 2}, .values = {{0, 0, 0, 1}, {x, y, z, w}, {0, 0, 0, 1}}},
                            {.path = "translation", .interpolation = "LINEAR", .times = {0, 1, 2}, .values = std::vector<vec4f>(3, {1, 2, 3, 0})}};
    Glb glb;
    tree.addTo(glb, "Nod");
    glb.add("skins", R"("joints":[1,2,3,4])");
    const Cooked cooked{glb};
    const auto& clip = cooked.info<ClipInfo>("Nod");
    EXPECT_EQ(clip.columns, 1U);
    EXPECT_EQ(clip.frames, 49U);
    std::vector<Transform> pose(clip.joints);
    clip.sample(cooked.data<ClipInfo>(), 1.0F, pose);
    const auto spine = as<usize>(numberOf(cooked.info<SkeletonInfo>(), "Spine"));
    EXPECT_EQ(pose[spine].position, vec3f(1, 2, 3));
    EXPECT_NEAR(pose[spine].rotation.x, x, 1e-4F);
}

namespace {
/// A file with the clips Run and Walk, and settings beside it
Sources walker(std::string_view settings) {
    auto tree = arm();
    tree.nodes[1].curves = {{.path = "translation", .interpolation = "LINEAR", .times = {0, 2}, .values = {{0, 0, 0, 0}, {1, 0, 0, 0}}}};
    Glb glb;
    tree.addTo(glb, "Run");
    glb.lists["animations"].push_back(glb.lists["animations"][0]);
    auto& walk = glb.lists["animations"][1];
    walk.replace(walk.find("Run"), 3, "Walk");
    glb.add("skins", R"("joints":[1,2,3,4])");
    glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}})}})});
    glb.addNode(R"("name":"Coat","mesh":0,"skin":0)");
    Sources ret{.files = {{"model.glb", glb.bytes()}}};
    ret.write("model.glb.lua", settings);
    return ret;
}
}  // namespace

TEST(CookAnimation, SettingsAddEventsAndSockets) {
    const auto sources = walker(R"(return {
        clips = { Walk = { loop = false, events = { { 1.5, "right foot" }, { 0.5, "left foot" } } } },
        sockets = { hand = { joint = "Arm", position = { 1, 2, 3 }, rotation = { 90, 0, 90 }, scale = 2 } },
    })");
    const Cooked cooked{sources.cook("model.glb")};
    const auto& walk = cooked.info<ClipInfo>("Walk");
    EXPECT_FALSE(walk.loop);
    ASSERT_EQ(walk.events.size(), 2U);
    EXPECT_EQ(fmt::format("{} {}, {} {}", walk.events[0].time, walk.events[0].name, walk.events[1].time, walk.events[1].name), "0.5 left foot, 1.5 right foot");
    EXPECT_TRUE(cooked.info<ClipInfo>("Run").loop);
    EXPECT_TRUE(cooked.info<ClipInfo>("Run").events.empty());

    const auto& sockets = cooked.info<MeshInfo>().sockets;
    ASSERT_EQ(sockets.size(), 1U);
    EXPECT_EQ(sockets[0].name, "hand");
    EXPECT_EQ(cooked.info<SkeletonInfo>().joints[sockets[0].joint].name, "Arm");
    // Around x first: y of the file becomes z, and stays there when it goes around z.
    const auto place = [&](vec3f in_file) { return vec3f{sockets[0].transform.matrix() * glm::inverse(TO_FILE) * vec4f{in_file, 1.0F}}; };
    EXPECT_LT(glm::distance(place({0, 1, 0}), vec3f{1, 2, 5}), 1e-5F);
    EXPECT_LT(glm::distance(place({1, 0, 0}), vec3f{1, 4, 3}), 1e-5F);
}

/// A mistake in the settings says where it is and what would be right.
TEST(CookAnimation, WrongNamesInSettingsAreErrors) {
    const auto error = [](std::string_view settings) { return walker(settings).error("model.glb"); };
    EXPECT_EQ(error("return {\n    clips = {\n        Wlk = { loop = false },\n    },\n}"),
              "model.glb.lua:3: clips.Wlk: there is no clip \"Wlk\", did you mean \"Walk\"? There are: Run, Walk");
    EXPECT_EQ(error("return {\n    sockets = { hand = {\n        joint = \"Hand\" } },\n}"),
              "model.glb.lua:3: sockets.hand.joint: there is no joint \"Hand\". There are: Hips, Leg, Spine, Arm");
    EXPECT_EQ(error("return {\n    clips = { Run = {\n        events = { { 2.5, \"stop\" } } } },\n}"),
              "model.glb.lua:3: clips.Run.events: \"stop\" at 2.5 never happens, because the clip ends at 2");
    Tree tree{.nodes = {{.name = "Hips"}}};
    Glb glb;
    tree.addTo(glb, "");
    glb.add("skins", R"("joints":[0])");
    Sources no_mesh{.files = {{"model.glb", glb.bytes()}}};
    no_mesh.write("model.glb.lua", "return {\n    sockets = {\n        hat = { joint = \"Hips\" } } }");
    EXPECT_EQ(no_mesh.error("model.glb"), "model.glb.lua:3: sockets.hat: there is no mesh in this file that could have it");
}

TEST(CookAnimation, WarnsAboutClipsThatMoveNothing) {
    Tree tree{.nodes = {{.name = "Door"}, {.name = "Joint"}}};
    tree.nodes[0].curves = {{.path = "scale", .interpolation = "LINEAR", .times = {0, 1}, .values = {vec4f{1}, vec4f{2}}}};
    Glb glb;
    tree.addTo(glb, "Open");
    glb.add("skins", R"("joints":[1])");
    // Blender exports the clips of every object with each of them, so many have keys that are all the same.
    const int times = glb.addValues(std::vector<f32>{0.0F, 1.0F});
    const int places = glb.addValues(std::vector<vec3f>{{0, 0, 0}, {0, 0, 0}});
    glb.add("animations",
            fmt::format(R"("name":"Wait","channels":[{{"sampler":0,"target":{{"node":1,"path":"translation"}}}}],"samplers":[{{"input":{},"output":{}}}])",
                        times, places));
    const Log log;
    const Cooked cooked{glb};
    EXPECT_EQ(log.text(),
              "model.glb: the clip \"Open\" moves no skeleton, so it is left out\nmodel.glb: the clip \"Wait\" never moves the skeleton \"Skeleton\"\n");
    EXPECT_EQ(cooked.file.find("Open", cook::Kind::CLIP), nullptr);
}

TEST(CookAnimation, WarnsAboutMeshesThatDoNotMoveWithTheirJoint) {
    const Tree tree{.nodes = {{.name = "Hand"}, {.name = "Grip", .parent = 0}, {.name = "Table"}}};
    Glb glb;
    tree.addTo(glb, "");
    glb.add("skins", R"("joints":[0])");
    glb.addMesh({Glb::primitive({{"POSITION", glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}})}})});
    for (const usize node : {1, 2}) {
        auto& text = glb.lists["nodes"][node];
        text.insert(text.size() - 1, R"(,"mesh":0)");
    }
    const Log log;
    const Cooked cooked{glb};
    EXPECT_EQ(log.text(), "model.glb: the mesh \"Grip\" hangs at the joint \"Hand\", but does not move with it, because it has no skin\n");
}

TEST(CookAnimation, RefusesWhatDoesNotFit) {
    const auto error = [](const Tree& tree, std::string_view joints) {
        Glb glb;
        tree.addTo(glb, "Wait");
        glb.add("skins", fmt::format(R"("name":"Snake","joints":[{}])", joints));
        const int joint = glb.addValues(std::vector<vec4<u16>>(3, {1, 0, 0, 0}));
        const int weight = glb.addValues(std::vector<vec4f>(3, {1, 0, 0, 0}));
        const int position = glb.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
        glb.addMesh({Glb::primitive({{"POSITION", position}, {"JOINTS_0", joint}, {"WEIGHTS_0", weight}})});
        glb.addNode(R"("name":"Skin","mesh":0,"skin":0)");
        return Sources{.files = {{"a.glb", glb.bytes()}}}.error("a.glb");
    };
    Tree snake;
    std::vector<int> joints(256);
    std::iota(joints.begin(), joints.end(), 0);
    std::ranges::for_each(joints, [&](int i) { snake.nodes.push_back({.name = fmt::format("Joint {}", i), .parent = i - 1}); });
    EXPECT_EQ(error(snake, fmt::format("{}", fmt::join(joints, ","))), "a.glb: the skeleton \"Snake\" has 256 joints, but between 1 and 255 are possible");
    joints.pop_back();
    EXPECT_EQ(error(snake, fmt::format("{}", fmt::join(joints, ","))), "nothing");
    EXPECT_EQ(error(snake, "0"), "a.glb: the mesh \"Skin\": a vertex needs joint 1, but its skeleton has only 1");
    EXPECT_EQ(error(snake, "0,1,0"), "a.glb: the skeleton \"Snake\" has the joint \"Joint 0\" twice");

    auto still = arm();
    still.nodes[1].curves = {{.path = "translation", .interpolation = "STEP", .times = {0, 1e6F}, .values = {vec4f{0}, vec4f{1}}}};
    EXPECT_EQ(error(still, "1,2"), "a.glb: the clip \"Wait\": 1000000 seconds are too long, together with the clips before it");
    auto huge = arm();
    huge.nodes[1].curves = huge.nodes[2].curves = {{.path = "scale", .interpolation = "LINEAR", .times = {0, 1}, .values = {vec4f{1}, vec4f{9e11F}}}};
    EXPECT_EQ(error(huge, "1,2"), "a.glb: the mesh \"Skin\": a clip makes it infinitely large");
}

/// A small file can say that every joint moves by the same million keys, or let a large mesh do something for an hour.
TEST(CookAnimation, WorkIsLimited) {
    Glb glb;
    constexpr usize KEYS = 600'000;
    glb.addView(std::string(KEYS, '\0'));
    const int zeros = glb.add("accessors", fmt::format(R"("componentType":5126,"type":"SCALAR","count":{})", KEYS));
    const int places = glb.add("accessors", fmt::format(R"("componentType":5126,"type":"VEC3","count":{})", KEYS));
    glb.addNode(R"("name":"Hips")");
    std::vector<std::string> channels(60, R"({"sampler":0,"target":{"node":0,"path":"translation"}})");
    glb.add("animations", fmt::format(R"("channels":[{}],"samplers":[{{"input":{},"output":{}}}])", fmt::join(channels, ","), zeros, places));
    glb.add("skins", R"("joints":[0])");
    const auto error = [&] { return Sources{.files = {{"a.glb", glb.bytes()}}}.error("a.glb"); };
    EXPECT_EQ(error(), "a.glb: all clips together have too many keys");

    auto cloth = orc(180);
    const int times = cloth.addValues(std::vector<f32>{0.0F, 700.0F});
    auto& clip = cloth.lists["animations"][0];
    clip = fmt::format(R"({{"channels":[{{"sampler":0,"target":{{"node":0,"path":"translation"}}}}],"samplers":[{{"input":{},"output":{}}}]}})", times,
                       cloth.addValues(std::vector<vec3f>{{0, 0, 0}, {1, 0, 0}}));
    glb = cloth;
    EXPECT_TRUE(error().contains(" vertices in 16802 poses are too many")) << error();
}
