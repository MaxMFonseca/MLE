#include "Heap.h"

#include <algorithm>
#include <tuple>

#include "Gpu.h"
#include "mle/core/Logger.h"
#include "mle/shaders/shared.h"

namespace mle {
namespace {
// Bindings of set 0
constexpr u32 SAMPLERS = 0;
constexpr u32 TEX = 1;
constexpr u32 IMG = 2;

/// The pixels of the pictures for number 0
constexpr u32 PICTURE_SIZE = 8;
template <typename T>
Bytes checker(const T& a, const T& b, u32 layers = 1) {
    std::vector<T> ret(usize{PICTURE_SIZE} * PICTURE_SIZE * layers);
    for (usize i = 0; i < ret.size(); ++i) {
        ret[i] = (i + (i / PICTURE_SIZE)) % 2 == 0 ? a : b;
    }
    return toBytes(ret);
}
}  // namespace

Heap::Heap() :
    device_(Gpu::i().device()) {
    createSamplers();
    createSets();
    createMissing();
}

Heap::~Heap() {
    device_.destroyDescriptorPool(pool_);
    device_.destroyPipelineLayout(layout_);
    device_.destroyDescriptorSetLayout(view_layout_);
    device_.destroyDescriptorSetLayout(images_layout_);
    for (const auto sampler : samplers_) {
        device_.destroySampler(sampler);
    }
}

void Heap::createSamplers() {
    using enum vk::SamplerAddressMode;
    constexpr f32 MAX_ANISOTROPY = 8.0F;
    const auto info = [](vk::Filter filter, vk::SamplerAddressMode beyond) {
        return vk::SamplerCreateInfo{
            .magFilter = filter,
            .minFilter = filter,
            .mipmapMode = filter == vk::Filter::eLinear ? vk::SamplerMipmapMode::eLinear : vk::SamplerMipmapMode::eNearest,
            .addressModeU = beyond,
            .addressModeV = beyond,
            .addressModeW = beyond,
            .maxLod = vk::LodClampNone,
        };
    };
    std::array<vk::SamplerCreateInfo, MLE_SAMPLERS> infos;
    infos[LINEAR_CLAMP] = info(vk::Filter::eLinear, eClampToEdge);
    infos[LINEAR_REPEAT] = info(vk::Filter::eLinear, eRepeat);
    infos[LINEAR_MIRROR] = info(vk::Filter::eLinear, eMirroredRepeat);
    infos[NEAREST_CLAMP] = info(vk::Filter::eNearest, eClampToEdge);
    infos[NEAREST_REPEAT] = info(vk::Filter::eNearest, eRepeat);
    infos[ANISO_REPEAT] = info(vk::Filter::eLinear, eRepeat);
    infos[ANISO_REPEAT].anisotropyEnable = vk::True;
    infos[ANISO_REPEAT].maxAnisotropy = std::min(MAX_ANISOTROPY, Gpu::i().card().props.limits.maxSamplerAnisotropy);
    infos[LINEAR_BLACK] = info(vk::Filter::eLinear, eClampToBorder);
    infos[LINEAR_BLACK].borderColor = vk::BorderColor::eFloatTransparentBlack;
    // Depth goes from 1, which is near, to 0. Beyond the edge it is 0, so nothing is in the way of the light there.
    infos[MLE_SHADOW] = info(vk::Filter::eLinear, eClampToBorder);
    infos[MLE_SHADOW].compareEnable = vk::True;
    infos[MLE_SHADOW].compareOp = vk::CompareOp::eGreaterOrEqual;
    infos[MLE_SHADOW].borderColor = vk::BorderColor::eFloatTransparentBlack;
    for (const auto& sampler : infos) {
        samplers_.push_back(unwrap(device_.createSampler(sampler)));
    }
}

void Heap::createSets() {
    using enum vk::DescriptorType;
    using enum vk::DescriptorBindingFlagBits;
    const std::array bindings = {
        vk::DescriptorSetLayoutBinding{SAMPLERS, eSampler, MLE_SAMPLERS, STAGES, samplers_.data()},
        vk::DescriptorSetLayoutBinding{TEX, eSampledImage, MAX_NUMBERS, STAGES},
        vk::DescriptorSetLayoutBinding{IMG, eStorageImage, MAX_NUMBERS, vk::ShaderStageFlagBits::eCompute},
    };
    // Numbers come and go while frames run that use others.
    constexpr vk::DescriptorBindingFlags CHANGES = eUpdateAfterBind | eUpdateUnusedWhilePending | ePartiallyBound;
    const std::array flags = {vk::DescriptorBindingFlags{}, CHANGES, CHANGES};
    const vk::DescriptorSetLayoutBindingFlagsCreateInfo flags_info{.bindingCount = flags.size(), .pBindingFlags = flags.data()};
    images_layout_ = unwrap(device_.createDescriptorSetLayout({
        .pNext = &flags_info,
        .flags = vk::DescriptorSetLayoutCreateFlagBits::eUpdateAfterBindPool,
        .bindingCount = bindings.size(),
        .pBindings = bindings.data(),
    }));
    // Not an address in the push constants, because older cards read uniform buffers faster. And not in the first set, because Vulkan
    // allows no uniform buffer with an offset in one that changes while it is used.
    const vk::DescriptorSetLayoutBinding view{0, eUniformBufferDynamic, 1, STAGES};
    view_layout_ = unwrap(device_.createDescriptorSetLayout({.bindingCount = 1, .pBindings = &view}));

    const std::array layouts = {images_layout_, view_layout_};
    const vk::PushConstantRange push{.stageFlags = STAGES, .size = MAX_PUSH_BYTES};
    layout_ = unwrap(device_.createPipelineLayout({
        .setLayoutCount = layouts.size(),
        .pSetLayouts = layouts.data(),
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &push,
    }));

    // One for each buffer that a frame uses at the moment. When it grows it doubles, so there are never many.
    constexpr u32 MAX_VIEW_SETS = 64;
    const std::array sizes = {
        vk::DescriptorPoolSize{eSampler, MLE_SAMPLERS},
        vk::DescriptorPoolSize{eSampledImage, MAX_NUMBERS},
        vk::DescriptorPoolSize{eStorageImage, MAX_NUMBERS},
        vk::DescriptorPoolSize{eUniformBufferDynamic, MAX_VIEW_SETS},
    };
    pool_ = unwrap(device_.createDescriptorPool({
        .flags = vk::DescriptorPoolCreateFlagBits::eUpdateAfterBind | vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
        .maxSets = 1 + MAX_VIEW_SETS,
        .poolSizeCount = sizes.size(),
        .pPoolSizes = sizes.data(),
    }));
    images_ = unwrap(device_.allocateDescriptorSets({.descriptorPool = pool_, .descriptorSetCount = 1, .pSetLayouts = &images_layout_})).front();
    Gpu::i().setName(images_, "Images");
}

void Heap::createMissing() {
    auto& gpu = Gpu::i();
    const auto create = [&](const std::string& name, Fmt format, Bytes pixels, u32 layers = 1, ImageUseFlags use = {}) -> const Image& {
        const ImageCI ci{.name = name, .format = format, .extent = {PICTURE_SIZE, PICTURE_SIZE}, .layers = layers, .cube = layers == 6, .use = use};
        return *pictures_.emplace_back(unwrap(gpu.upload(ci, std::move(pixels))));
    };
    constexpr u32 MAGENTA = 0xFF'FF'00'FF;
    constexpr u32 BLACK = 0xFF'00'00'00;
    const auto& color = create("Missing", Fmt::RGBA8, checker(MAGENTA, BLACK, 6), 6);
    const auto& integer = create("Missing integers", Fmt::R32_UINT, checker(MAGENTA, BLACK));
    const auto& depth = create("Missing depth", Fmt::D32F, checker(1.0F, 0.0F));
    // The format with the largest pixels: whichever one a shader takes it for, everything it writes stays in this memory.
    const auto& written = create("Missing to write", Fmt::RGBA32F, checker(vec4f{1, 0, 1, 1}, vec4f{0, 0, 0, 1}), 1, ImageUseFlagBits::STORAGE);
    const auto& written_integers =
        create("Missing large integers to write", Fmt::RGBA32_UINT, checker(vec4u{MAGENTA, 0, 0, 1}, vec4u{BLACK, 0, 0, 1}), 1, ImageUseFlagBits::STORAGE);
    // The only one for which Vulkan promises atomics
    const auto& written_integer = create("Missing integers to write", Fmt::R32_UINT, checker(MAGENTA, BLACK), 1, ImageUseFlagBits::STORAGE);

    missing_[0] = {color.view({.layers = 1}), color.view({.array = true}), color.view(), integer.view(), depth.view(), depth.view({.array = true})};
    missing_[1] = {written.view(), written_integer.view(), written_integers.view()};
    for (const auto use : {Use::READ, Use::WRITE}) {
        const auto& missing = missing_.at(std::to_underlying(use));
        write(use, 0, MAX_NUMBERS, missing.front());  // So no number ever leads to random memory.
        for (u32 i = 1; i < MAX_NUMBERS; ++i) {
            if (i < missing.size()) {
                write(use, i, 1, missing[i]);
            } else {
                free_.at(std::to_underlying(use)).push_back(i);
            }
        }
    }

    // They have to be there in the first frame.
    const auto uploads = gpu.waitUploads().value_or(GpuPoint{});
    const auto cmd = gpu.queue().begin("Missing");
    for (const auto* image : {&written, &written_integer, &written_integers}) {
        const vk::ImageMemoryBarrier2 to_general{
            .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
            .oldLayout = Image::UPLOADED,
            .newLayout = vk::ImageLayout::eGeneral,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image = image->vk(),
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        };
        cmd.pipelineBarrier2({.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &to_general});
    }
    std::ignore = gpu.queue().submit({.cmds = {&cmd, 1}, .after = {&uploads, 1}});  // When the card is lost, the first frame says so.
}

void Heap::write(Use use, u32 first, u32 count, vk::ImageView view) const {
    const bool read = use == Use::READ;
    const std::vector infos(count, vk::DescriptorImageInfo{.imageView = view, .imageLayout = read ? Image::UPLOADED : vk::ImageLayout::eGeneral});
    const vk::WriteDescriptorSet write{
        .dstSet = images_,
        .dstBinding = read ? TEX : IMG,
        .dstArrayElement = first,
        .descriptorCount = count,
        .descriptorType = read ? vk::DescriptorType::eSampledImage : vk::DescriptorType::eStorageImage,
        .pImageInfo = infos.data(),
    };
    device_.updateDescriptorSets(write, {});  // Threads can do this at the same time, because each one has numbers of its own.
}

u32 Heap::add(Use use, vk::ImageView view) {
    u32 ret = 0;
    {
        std::scoped_lock lock(mutex_);
        auto& free = free_.at(std::to_underlying(use));
        if (free.empty()) {
            MLE_E_EVERY(1s, "All {} numbers for images that shaders {} are taken. The next images are not seen.", MAX_NUMBERS,
                        use == Use::READ ? "read" : "write");
            return 0;
        }
        ret = free.front();
        free.pop_front();
    }
    write(use, ret, 1, view);
    return ret;
}

void Heap::remove(Use use, u32 number, u32 missing) {
    write(use, number, 1, missing_.at(std::to_underlying(use)).at(missing));
    std::scoped_lock lock(mutex_);
    free_.at(std::to_underlying(use)).push_back(number);
}

vk::DescriptorSet Heap::createViewSet(vk::Buffer buffer) const {
    const auto ret = unwrap(device_.allocateDescriptorSets({.descriptorPool = pool_, .descriptorSetCount = 1, .pSetLayouts = &view_layout_})).front();
    const vk::DescriptorBufferInfo info{.buffer = buffer, .range = MAX_VIEW_BYTES};
    const vk::WriteDescriptorSet write{
        .dstSet = ret,
        .descriptorCount = 1,
        .descriptorType = vk::DescriptorType::eUniformBufferDynamic,
        .pBufferInfo = &info,
    };
    device_.updateDescriptorSets(write, {});
    return ret;
}

void Heap::destroyViewSet(vk::DescriptorSet set) const {
    check(device_.freeDescriptorSets(pool_, set));
}
}  // namespace mle
