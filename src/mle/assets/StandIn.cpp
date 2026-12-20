#include "StandIn.h"

#include <array>
#include <utility>
#include <vector>

#include "mle/cook/Builder.h"
#include "mle/cook/Math.h"
#include "mle/gpu/Gpu.h"

namespace mle::assets {
namespace {
constexpr u32 PICTURE_SIZE = 8;

std::pair<cook::MeshInfo, Bytes> makeBox() {
    std::vector<vec3f> positions;
    std::vector<cook::MeshInfo::Attributes> attributes;
    std::vector<u16> indices;
    for (glm::length_t axis = 0; axis < 3; ++axis) {
        for (const f32 side : {-1.0F, 1.0F}) {
            vec3f normal{0.0F};
            normal[axis] = side;
            vec3f right{0.0F};
            right[(axis + 1) % 3] = 1.0F;
            const vec3f up = glm::cross(normal, right);
            const auto first = as<u16>(positions.size());
            for (const vec2f at : {vec2f{0.0F, 0.0F}, {1.0F, 0.0F}, {1.0F, 1.0F}, {0.0F, 1.0F}}) {
                positions.push_back(((normal + ((2.0F * at.x - 1.0F) * right) + ((2.0F * at.y - 1.0F) * up)) * 0.5F) + vec3f{0.0F, 0.0F, 0.5F});
                attributes.push_back({
                    .normal = cook::packDirection(normal),
                    .tangent = cook::packDirection(right),
                    .uv = {at.x, 1.0F - at.y},
                    .color = vec4u8{255},
                });
            }
            for (const int corner : {0, 1, 2, 0, 2, 3}) {
                indices.push_back(as<u16>(first + corner));
            }
        }
    }
    const auto box = AABB::fromPoints(positions);
    const auto vertices = as<u32>(positions.size());
    const auto corners = as<u32>(indices.size());
    cook::MeshInfo info{
        .box = box,
        .sphere = {box.center(), glm::length(box.halfSize())},
        .unposed = box,
        .vertices = vertices,
        .indices = corners,
        .errors = {0.0F},
        .submeshes = {{.vertices = vertices, .lods = {{.indices = corners}}}},
    };
    Bytes data;
    cook::append(data, positions);
    cook::append(data, attributes);
    cook::append(data, indices);
    return {std::move(info), std::move(data)};
}
}  // namespace

FrontHnd makeStandIn() {
    cook::Builder out;
    auto [box, box_data] = makeBox();
    out.add("", std::move(box), std::move(box_data));

    Bytes joint;
    cook::append(joint, std::vector<std::array<vec4f, 3>>{{vec4f{1.0F, 0.0F, 0.0F, 0.0F}, vec4f{0.0F, 1.0F, 0.0F, 0.0F}, vec4f{0.0F, 0.0F, 1.0F, 0.0F}}});
    const u32 skeleton = out.add("", cook::SkeletonInfo{.joints = {{}}}, std::move(joint));

    Bytes clip;
    cook::append(clip, std::vector<cook::ClipInfo::Track>{{}, {.offset = {0.0F, 0.0F, 0.0F, 1.0F}}, {.offset = vec4f{1.0F}}});
    cook::append(clip, std::vector<vec4<u16>>{});
    out.add("", cook::ClipInfo{.skeleton = skeleton, .joints = 1, .duration = 1.0F, .frames = 1}, std::move(clip));

    out.add("", cook::MaterialInfo{});
    out.add("", cook::TextureInfo{.width = PICTURE_SIZE, .height = PICTURE_SIZE}, Bytes(usize{PICTURE_SIZE} * PICTURE_SIZE * 4));

    auto ret = std::make_shared<Front>();
    ret->name = "stand-in";
    ret->bytes = out.finish(0, cook::Quality::FAST, {{.name = ret->name}});
    ret->file = cook::File::open(ret->bytes).value();
    return ret;
}

ImageHnd makeStandInPicture(const std::string& name, vec4u8 dark, vec4u8 bright) {
    std::vector<vec4u8> pixels;
    for (u32 i = 0; i < PICTURE_SIZE * PICTURE_SIZE; ++i) {
        const vec2u field = vec2u{i % PICTURE_SIZE, i / PICTURE_SIZE} * 2U / PICTURE_SIZE;
        pixels.push_back(field.x == field.y ? bright : dark);
    }
    return unwrap(Gpu::i().upload(ImageCI{.name = name, .format = Fmt::RGBA8_SRGB, .extent = vec2u{PICTURE_SIZE}}, toBytes(pixels)));
}
}  // namespace mle::assets
