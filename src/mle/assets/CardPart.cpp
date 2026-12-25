#include "CardPart.h"

#include <cstring>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "mle/gpu/Gpu.h"
#include "mle/shaders/model.h"

namespace mle::assets {
namespace {
static_assert(sizeof(MeshAttributes) == sizeof(cook::MeshInfo::Attributes));
static_assert(sizeof(MeshSkin) == sizeof(cook::MeshInfo::Skin));
static_assert(sizeof(ClipTrack) == sizeof(cook::ClipInfo::Track));
static_assert(sizeof(ClipSample) == sizeof(vec4<u16>));

Fmt formatOf(cook::TextureFormat format) {
    switch (format) {
        case cook::TextureFormat::RGBA8:
            return Fmt::RGBA8;
        case cook::TextureFormat::RGBA8_SRGB:
            return Fmt::RGBA8_SRGB;
        case cook::TextureFormat::BC4:
            return Fmt::BC4;
        case cook::TextureFormat::BC5:
            return Fmt::BC5;
        case cook::TextureFormat::BC7:
            return Fmt::BC7;
        case cook::TextureFormat::BC7_SRGB:
            return Fmt::BC7_SRGB;
    }
    MLE_UNREACHABLE;
}

/// Everything that a shader needs to know about a joint is in one place.
Bytes jointsOf(const cook::SkeletonInfo& info, std::span<const u8> data) {
    const auto inverse_bind = info.data(data).inverse_bind;
    std::vector<SkeletonJoint> ret(info.joints.size());
    for (usize i = 0; i < ret.size(); ++i) {
        const auto& [name, parent, rest] = info.joints[i];
        const auto& turn = rest.rotation;
        ret[i] = {
            .inverse_bind_x = inverse_bind[i][0],
            .inverse_bind_y = inverse_bind[i][1],
            .inverse_bind_z = inverse_bind[i][2],
            .rest_rotation = {turn.x, turn.y, turn.z, turn.w},
            .rest_position = rest.position,
            .parent = parent,
            .rest_scale = rest.scale,
            .pad = 0,
        };
    }
    return toBytes(ret);
}

u64 sizeWithout(u32 skipped, const cook::Part& part) {
    const auto* const texture = std::get_if<cook::TextureInfo>(&part.info);
    return texture != nullptr ? part.size - texture->offset(skipped) : part.size;
}
}  // namespace

CardPart::CardPart(const cook::Part& part, u32 skipped) :
    hash(part.hash),
    skipped(skipped),
    bytes(sizeWithout(skipped, part)) {
}

CardPart::~CardPart() {
    if (place.block) {
        Pool::giveBack(std::move(place), upload_);
    }
}

void CardPart::send(const cook::Part& part, Bytes data, Pool& pool, const std::string& name) {
    const auto* const texture = std::get_if<cook::TextureInfo>(&part.info);
    result_ = texture != nullptr ? sendImage(*texture, std::move(data), name) : sendData(part, std::move(data), pool);
    is_sent_.store(true, std::memory_order_release);
}

Result CardPart::sendData(const cook::Part& part, Bytes data, Pool& pool) {
    if (part.kind() != cook::Kind::MESH) {
        copy = std::make_shared<const Bytes>(data);
    }
    if (const auto* const skeleton = std::get_if<cook::SkeletonInfo>(&part.info)) {
        data = jointsOf(*skeleton, *copy);
    }
    auto place_r = pool.take(data.size());
    if (!place_r) {
        return place_r.error();
    }
    place = std::move(*place_r);
    const auto upload_r = Gpu::i().uploadUnused(place.buffer(), place.offset, std::move(data));
    if (!upload_r) {
        return upload_r.error();
    }
    upload_ = *upload_r;
    return Result::OK;
}

Result CardPart::sendImage(const cook::TextureInfo& info, Bytes data, const std::string& name) {
    const ImageCI ci{.name = name, .format = formatOf(info.format), .extent = info.size(skipped), .mips = info.mips - skipped};
    // Every mip in a file begins at a multiple of 16, and here they come without gaps. So only the smallest ones have to move.
    usize size = 0;
    for (u32 mip = skipped; mip < info.mips; ++mip) {
        if (const usize from = info.offset(mip); from != size) {
            std::memmove(data.data() + size, data.data() + from, info.bytes(mip));
        }
        size += info.bytes(mip);
    }
    data.resize(size);
    auto image_r = Gpu::i().upload(ci, std::move(data));
    if (!image_r) {
        return image_r.error();
    }
    image = std::move(*image_r);
    return Result::OK;
}

CardPart::State CardPart::state() const {
    if (!is_sent_.load(std::memory_order_acquire)) {
        return State::ON_ITS_WAY;
    }
    if (isError(result_)) {
        return result_ == Result::ALLOCATION_FAILED ? State::NO_ROOM : State::FAILED;
    }
    return (image ? image->ready() : Gpu::i().ready(upload_)) ? State::READY : State::ON_ITS_WAY;
}
}  // namespace mle::assets
