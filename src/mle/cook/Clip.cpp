#include "Clip.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <unordered_map>
#include <vector>

#include "Builder.h"

namespace mle::cook {
namespace {
/// How a part of a transform changes
struct Curve {
    std::vector<f32> times;
    std::vector<vec4f> values;  // CUBIC_SPLINE has three for each time: the tangent before it, the value, and the tangent behind it.
    cgltf_interpolation_type interpolation = cgltf_interpolation_type_linear;

    [[nodiscard]] vec4f at(f32 time, bool is_rotation) const {
        const bool is_cubic = interpolation == cgltf_interpolation_type_cubic_spline;
        const auto key = [&](usize i) { return is_cubic ? values[(i * 3) + 1] : values[i]; };
        const auto next = as<usize>(std::ranges::upper_bound(times, time) - times.begin());
        if (next == 0 || next == times.size() || interpolation == cgltf_interpolation_type_step) {
            return key(next == 0 ? 0 : next - 1);
        }
        const f32 length = times[next] - times[next - 1];
        const f32 t = (time - times[next - 1]) / length;
        const auto a = key(next - 1);
        const auto b = key(next);
        if (is_cubic) {
            const f32 t2 = t * t;
            const f32 t3 = t2 * t;
            const auto from = values[((next - 1) * 3) + 2] * length;
            const auto to = values[next * 3] * length;
            return (a * ((2.0F * t3) - (3.0F * t2) + 1.0F)) + (from * (t3 - (2.0F * t2) + t)) + (b * ((3.0F * t2) - (2.0F * t3))) + (to * (t3 - t2));
        }
        if (is_rotation) {
            const auto q = slerp(glm::normalize(quat{a.w, a.x, a.y, a.z}), glm::normalize(quat{b.w, b.x, b.y, b.z}), t);
            return {q.x, q.y, q.z, q.w};
        }
        return glm::mix(a, b, t);
    }
};

/// All curves of an animation
class Curves final {
  public:
    explicit Curves(const cgltf_animation& animation) {
        for (const auto& channel : std::span{animation.channels, animation.channels_count}) {
            const auto path = channel.target_path;
            const bool is_transform =
                path == cgltf_animation_path_type_translation || path == cgltf_animation_path_type_rotation || path == cgltf_animation_path_type_scale;
            if (channel.target_node == nullptr || !is_transform) {
                continue;
            }
            const auto& sampler = *channel.sampler;
            Curve curve{.times = Gltf::values<f32>(sampler.input), .values = Gltf::values<vec4f>(sampler.output), .interpolation = sampler.interpolation};
            if (curve.values.empty()) {
                std::ranges::transform(Gltf::values<vec3f>(sampler.output), std::back_inserter(curve.values), [](vec3f v) { return vec4f{v, 0.0F}; });
            }
            const usize count = curve.times.size() * (curve.interpolation == cgltf_interpolation_type_cubic_spline ? 3 : 1);
            if (curve.times.empty() || curve.values.size() != count || !std::ranges::is_sorted(curve.times)) {
                broken_ = true;
                continue;
            }
            begin_ = std::min(begin_, curve.times.front());
            end_ = std::max(end_, curve.times.back());
            curves_[channel.target_node].at(as<usize>(path - cgltf_animation_path_type_translation)) = std::move(curve);
        }
    }

    [[nodiscard]] bool isBroken() const { return broken_; }
    [[nodiscard]] bool move(const cgltf_node& node) const { return curves_.contains(&node); }
    [[nodiscard]] f32 duration() const { return end_ - begin_; }
    /// The time of a sample. The last one is exactly at the last key, and a sum could be a bit before it.
    [[nodiscard]] f32 timeOf(usize sample, usize steps) const { return sample == steps ? end_ : begin_ + (duration() * as<f32>(sample) / as<f32>(steps)); }

    [[nodiscard]] Transform at(const cgltf_node& node, f32 time) const {
        auto ret = Gltf::transformOf(node);
        if (const auto it = curves_.find(&node); it != curves_.end()) {
            const auto& [position, rotation, scale] = it->second;
            if (!position.times.empty()) {
                ret.position = vec3f{position.at(time, false)};
            }
            if (!rotation.times.empty()) {
                const auto r = rotation.at(time, true);
                ret.rotation = glm::normalize(quat{r.w, r.x, r.y, r.z});
            }
            if (!scale.times.empty()) {
                ret.scale = vec3f{scale.at(time, false)};
            }
        }
        return ret;
    }

  private:
    std::unordered_map<const cgltf_node*, std::array<Curve, 3>> curves_;
    f32 begin_ = inf<f32>();
    f32 end_ = 0.0F;
    bool broken_ = false;
};

/// Fills in the tracks and samples for poses that are all in one list.
std::pair<ClipInfo, Bytes> encode(std::vector<Transform> poses, usize joints, f32 duration) {
    ClipInfo info{.joints = as<u32>(joints), .duration = duration, .frames = as<u32>(poses.size() / joints)};
    for (usize i = joints; i < poses.size(); ++i) {
        // A rotation is the same when all its numbers are turned around, but between them it is not.
        if (glm::dot(poses[i].rotation, poses[i - joints].rotation) < 0.0F) {
            poses[i].rotation = -poses[i].rotation;
        }
    }
    const auto value = [&](usize frame, usize track) {
        const auto& pose = poses[(frame * joints) + (track / 3)];
        const auto& r = pose.rotation;
        return track % 3 == 0 ? vec4f{pose.position, 0.0F} : track % 3 == 1 ? vec4f{r.x, r.y, r.z, r.w} : vec4f{pose.scale, 0.0F};
    };
    std::vector<ClipInfo::Track> tracks(joints * 3);
    std::vector<usize> moving;
    for (usize i = 0; i < tracks.size(); ++i) {
        const auto first = value(0, i);
        auto low = first;
        auto high = first;
        for (usize frame = 1; frame < info.frames; ++frame) {
            low = glm::min(low, value(frame, i));
            high = glm::max(high, value(frame, i));
        }
        const auto largest = glm::max(glm::abs(low), glm::abs(high));
        const auto range = high - low;
        constexpr f32 NOISE = 2e-6F;  // Relative to the largest number
        if (std::max({range.x, range.y, range.z, range.w}) <= NOISE * std::max({largest.x, largest.y, largest.z, largest.w})) {
            tracks[i].offset = first;
        } else {
            tracks[i] = {.offset = low, .scale = range, .column = as<u32>(moving.size())};
            moving.push_back(i);
        }
    }
    info.columns = as<u32>(moving.size());
    std::vector<vec4<u16>> samples;
    samples.reserve(info.frames * moving.size());
    for (usize frame = 0; frame < info.frames; ++frame) {
        for (const usize i : moving) {
            const auto part = (value(frame, i) - tracks[i].offset) / glm::max(tracks[i].scale, min<f32>());
            samples.emplace_back((glm::clamp(part, 0.0F, 1.0F) * 65535.0F) + 0.5F);
        }
    }
    Bytes data;
    append(data, tracks);
    append(data, samples);
    return {std::move(info), std::move(data)};
}

/// How far a joint is away from its place, relative to the size of the model. A wrong rotation or scale counts as much as it moves something
/// that the joint holds at a tenth of this size.
f32 errorOf(const std::vector<mat4f>& expected, const std::vector<mat4f>& actual, const std::vector<mat4f>& rest, f32 size) {
    f32 ret = 0.0F;
    for (usize i = 0; i < expected.size(); ++i) {
        ret = std::max(ret, glm::distance(expected[i][3], actual[i][3]) / size);
        for (glm::length_t axis = 0; axis < 3; ++axis) {
            // Something can be hidden by a scale of 0, at rest or in the clip.
            const f32 length = std::max({glm::length(rest[i][axis]), glm::length(expected[i][axis]), min<f32>()});
            ret = std::max(ret, glm::distance(expected[i][axis], actual[i][axis]) / length * 0.1F);
        }
    }
    return ret;
}
}  // namespace

std::expected<std::optional<std::pair<ClipInfo, Bytes>>, std::string> cookClip(const cgltf_animation& animation, Skeleton& skeleton, usize max_frames) {
    // Samples per second. The lowest number that is exact enough counts, and the last one for a jump, which never is. In most files there is a
    // key 24 or 30 times per second.
    constexpr std::array RATES{24.0F, 30.0F, 60.0F, 120.0F};
    constexpr f32 MAX_ERROR = 0.001F;

    const Curves curves{animation};
    if (curves.isBroken()) {
        return std::unexpected("the times and the values of a curve do not fit to each other");
    }
    if (std::ranges::none_of(skeleton.nodes,
                             [&](const auto& nodes) { return std::ranges::any_of(nodes, [&](const auto* node) { return curves.move(*node); }); })) {
        return std::nullopt;
    }
    const auto steps_for = [&](f32 rate) { return curves.duration() > 0.0F ? as<usize>(std::max(std::round(curves.duration() * rate), 1.0F)) : 0; };
    if (steps_for(RATES[0]) >= max_frames) {
        return std::unexpected(fmt::format("{:.0f} seconds are too long, together with the clips before it", curves.duration()));
    }

    const usize joints = skeleton.nodes.size();
    // Blender starts at frame 1, and nobody wants to see the first pose for longer in every loop. So a clip begins with its first key.
    const auto add_pose = [&](f32 time_in_file, std::vector<Transform>& out) {
        skeleton.pose([&](const cgltf_node& node) { return curves.at(node, time_in_file); }, out);
    };
    const auto rest = skeleton.toModel(skeleton.rest);
    const f32 size = skeleton.size();
    const auto is_exact = [&](const ClipInfo& info, const ClipInfo::Data& data) {
        std::vector<Transform> expected;
        std::vector<Transform> actual(joints);
        const usize count = usize{info.frames - 1} * 4;
        for (usize i = 0; i <= count; ++i) {  // Also between the samples
            expected.clear();
            add_pose(curves.timeOf(i, count), expected);
            info.sample(data, count > 0 ? info.duration * as<f32>(i) / as<f32>(count) : 0.0F, actual);
            if (errorOf(skeleton.toModel(expected), skeleton.toModel(actual), rest, size) > MAX_ERROR) {
                return false;
            }
        }
        return true;
    };

    for (usize r = 0;; ++r) {
        const usize steps = steps_for(RATES.at(r));
        const bool is_last = r + 1 == RATES.size() || steps_for(RATES.at(r + 1)) >= max_frames;
        std::vector<Transform> poses;
        for (usize i = 0; i <= steps; ++i) {
            add_pose(curves.timeOf(i, steps), poses);
        }
        auto clip = encode(std::move(poses), joints, curves.duration());
        const auto& [info, bytes] = clip;
        const auto data = info.data(bytes);
        if (!is_last && !is_exact(info, data)) {
            continue;
        }
        std::vector<Transform> pose(joints);
        for (usize i = 0; i <= steps; ++i) {
            info.sample(data, steps > 0 ? info.duration * as<f32>(i) / as<f32>(steps) : 0.0F, pose);
            skeleton.addPose(pose);
        }
        return clip;
    }
}
}  // namespace mle::cook
