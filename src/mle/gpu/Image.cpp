#include "Image.h"

#include <algorithm>

#include "Gpu.h"
#include "mle/core/Logger.h"
#include "mle/shaders/shared.h"
#include "mle/utils/String.h"

namespace mle {
namespace {
/// What is wrong with the values, or nothing.
std::string mistakeIn(const ImageCI& ci) {
    const auto& card = Gpu::i().card();
    const auto& limits = card.props.limits;
    const u32 max_size = limits.maxImageDimension2D;
    if (ci.format == Fmt::UNDEFINED) {
        return "it has no format";
    }
    if (ci.extent.x == 0 || ci.extent.y == 0 || ci.extent.x > max_size || ci.extent.y > max_size) {
        return fmt::format("{}x{} is not from 1x1 to {}x{}", ci.extent.x, ci.extent.y, max_size, max_size);
    }
    if (ci.mips == 0 || ci.mips > mipCount(ci.extent)) {
        return fmt::format("{} mips are not from 1 to {}", ci.mips, mipCount(ci.extent));
    }
    if (ci.layers == 0 || ci.layers > limits.maxImageArrayLayers) {
        return fmt::format("{} layers are not from 1 to {}", ci.layers, limits.maxImageArrayLayers);
    }
    if (ci.cube && (ci.layers != 6 || ci.extent.x != ci.extent.y)) {
        return "a cube has 6 square layers";
    }

    using enum vk::FormatFeatureFlagBits2;
    const bool depth = fmtInfo(ci.format).aspect == vk::ImageAspectFlagBits::eDepth;
    const auto can = card.formats.at(std::to_underlying(ci.format));
    if (ci.use.have(ImageUseFlagBits::TARGET) && !(can & (depth ? eDepthStencilAttachment : eColorAttachment))) {
        return fmt::format("nothing can be drawn into {}", ci.format);
    }
    if (ci.use.have(ImageUseFlagBits::STORAGE) && !(can & eStorageImage)) {
        return fmt::format("shaders cannot write {}", ci.format);
    }
    return {};
}

vk::ImageUsageFlags usageFor(const ImageCI& ci) {
    using enum vk::ImageUsageFlagBits;
    vk::ImageUsageFlags ret = eSampled | eTransferSrc | eTransferDst;
    if (ci.use.have(ImageUseFlagBits::TARGET)) {
        ret |= fmtInfo(ci.format).aspect == vk::ImageAspectFlagBits::eDepth ? eDepthStencilAttachment : eColorAttachment;
    }
    if (ci.use.have(ImageUseFlagBits::STORAGE)) {
        ret |= eStorage;
    }
    return ret;
}
}  // namespace

bool Image::shared() const {
    // Sharing turns off the compression that drivers do by themselves, so nothing that shaders write is shared. Depth can only be copied by
    // a queue that draws.
    return ci_.use.none() && fmtInfo(ci_.format).aspect == vk::ImageAspectFlagBits::eColor;
}

Expected<ImageHnd> Image::create(const ImageCI& ci) {
    auto& gpu = Gpu::i();
    MLE_CHECK(!ci.name.empty(), "an image needs a name");
    if (const auto mistake = mistakeIn(ci); !mistake.empty()) {
        MLE_E("Image '{}' is not possible: {}.", ci.name, mistake);
        return std::unexpected(Result::INVALID_ARGUMENT);
    }

    ImageHnd ret{new Image(ci)};  // The constructor is private
    const auto families = gpu.families();
    const vk::ImageCreateInfo info{
        .flags = ci.cube ? vk::ImageCreateFlagBits::eCubeCompatible : vk::ImageCreateFlags{},
        .imageType = vk::ImageType::e2D,
        .format = fmtInfo(ci.format).vk,
        .extent = {ci.extent.x, ci.extent.y, 1},
        .mipLevels = ci.mips,
        .arrayLayers = ci.layers,
        .usage = usageFor(ci),
        .sharingMode = ret->shared() && families.size() > 1 ? vk::SharingMode::eConcurrent : vk::SharingMode::eExclusive,
        .queueFamilyIndexCount = as<u32>(families.size()),
        .pQueueFamilyIndices = families.data(),
    };
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    VkImage image = nullptr;
    const auto res = vk::Result{vmaCreateImage(gpu.allocator(), info, &memory, &image, &ret->allocation_, nullptr)};
    if (res != vk::Result::eSuccess) {
        MLE_E("No memory for image '{}' with {}: {}", ci.name, bytesToString(imageBytes(ci.format, ci.extent, ci.mips, ci.layers)), vk::to_string(res));
        return std::unexpected(gpu.failed(res));
    }
    ret->image_ = image;
    gpu.setName(ret->image_, ci.name);
    vmaSetAllocationName(gpu.allocator(), ret->allocation_, ci.name.c_str());
    return ret;
}

Image::~Image() {
    if (image_ && Gpu::running()) {  // Otherwise shutdown() has complained about it.
        auto& gpu = Gpu::i();
        auto destroy = [device = gpu.device(), allocator = gpu.allocator(), image = image_, allocation = allocation_, format = format(),
                        views = std::move(views_)] {
            for (const auto& view : views) {
                if (view.tex != 0) {
                    Gpu::i().heap().remove(Heap::Use::READ, view.tex, view.missing);
                }
                if (view.img != 0) {
                    const u32 integers = format == Fmt::R32_UINT ? MLE_MISSING_IMG_UINT : MLE_MISSING_IMG_UINT4;
                    Gpu::i().heap().remove(Heap::Use::WRITE, view.img, view.missing == MLE_MISSING_UINT ? integers : MLE_MISSING_IMG);
                }
                device.destroyImageView(view.vk);
            }
            if (allocation != nullptr) {
                vmaDestroyImage(allocator, image, allocation);
            }
        };
        gpu.retire(std::move(destroy), {last_upload_.load(std::memory_order_acquire)});
    }
}

bool Image::ready() const {
    return Gpu::i().ready(first_upload_);
}

Image::View& Image::findView(ImageRange range) const {
    MLE_ASSERT(range.mip < ci_.mips && range.layer < ci_.layers, "image '{}' has {} mips and {} layers", ci_.name, ci_.mips, ci_.layers);
    range.mips = std::min(range.mips, ci_.mips - range.mip);
    range.layers = std::min(range.layers, ci_.layers - range.layer);
    const auto known = std::ranges::find(views_, range, &View::range);
    if (known != views_.end()) {
        return *known;
    }

    const auto& info = fmtInfo(ci_.format);
    const bool cube = ci_.cube && range.layers == ci_.layers && !range.array;
    const bool plain = range.layers == 1 && !range.array;
    const auto& gpu = Gpu::i();
    const auto view = unwrap(gpu.device().createImageView({
        .image = image_,
        .viewType = cube ? vk::ImageViewType::eCube : (plain ? vk::ImageViewType::e2D : vk::ImageViewType::e2DArray),
        .format = info.vk,
        .subresourceRange = {info.aspect, range.mip, range.mips, range.layer, range.layers},
    }));
    const bool whole = range.mips == ci_.mips && range.layers == ci_.layers;
    gpu.setName(view, whole ? ci_.name : fmt::format("{} mip {}+{} layer {}+{}", ci_.name, range.mip, range.mips, range.layer, range.layers));

    u32 missing = cube ? MLE_MISSING_CUBE : (plain ? MLE_MISSING : MLE_MISSING_ARRAY);
    if (info.aspect == vk::ImageAspectFlagBits::eDepth && !cube) {
        missing = plain ? MLE_MISSING_DEPTH : MLE_MISSING_DEPTH_ARRAY;
    } else if (info.integer) {
        missing = MLE_MISSING_UINT;
    }
    return views_.emplace_back(range, view, missing);
}

vk::ImageView Image::view(const ImageRange& range) const {
    std::scoped_lock lock(views_mutex_);
    return findView(range).vk;
}

TexId Image::tex(const ImageRange& range) const {
    if (!ready()) {
        return 0;
    }
    std::scoped_lock lock(views_mutex_);
    auto& view = findView(range);
    if (view.tex == 0) {
        view.tex = Gpu::i().heap().add(Heap::Use::READ, view.vk);
    }
    return view.tex;
}

ImgId Image::img(u32 mip, u32 layer) const {
    MLE_CHECK(ci_.use.have(ImageUseFlagBits::STORAGE), "image '{}' was created without ImageUse::STORAGE", ci_.name);
    std::scoped_lock lock(views_mutex_);
    auto& view = findView({.mip = mip, .mips = 1, .layer = layer, .layers = 1});
    if (view.img == 0) {
        view.img = Gpu::i().heap().add(Heap::Use::WRITE, view.vk);
    }
    return view.img;
}
}  // namespace mle
