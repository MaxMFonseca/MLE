#include <array>
#include <vector>

#include "GpuTest.h"

// The validation layer only knows what shaders use when it is in plain descriptors, like here: never through addresses or arrays of descriptors.

namespace {
// layout(binding = 0) uniform texture2D image;
// layout(binding = 1) buffer Out { vec4 color; };
// void main() { color = texelFetch(image, ivec2(0), 0); }
// clang-format off
constexpr std::array<u32, 132> SHADER = {
    0x7230203, 0x10600, 0x70000, 0x15, 0, 0x20011, 1, 0x3000e, 0, 1, 0x7000f, 5, 1, 0x6e69616d, 0, 2, 3, 0x60010, 1, 0x11, 1, 1, 1, 0x30047, 4, 2, 0x50048,
    4, 0, 0x23, 0, 0x40047, 2, 0x22, 0, 0x40047, 2, 0x21, 0, 0x40047, 3, 0x22, 0, 0x40047, 3, 0x21, 1, 0x20013, 5, 0x30021, 6, 5, 0x40015, 7, 0x20, 0,
    0x4002b, 7, 8, 0, 0x40017, 9, 7, 2, 0x3002e, 9, 0xa, 0x30016, 0xb, 0x20, 0x40017, 0xc, 0xb, 4, 0x90019, 0xd, 0xb, 1, 0, 0, 0, 1, 0, 0x40020, 0xe, 0, 0xd,
    0x4003b, 0xe, 2, 0, 0x3001e, 4, 0xc, 0x40020, 0xf, 0xc, 4, 0x4003b, 0xf, 3, 0xc, 0x40020, 0x10, 0xc, 0xc, 0x50036, 5, 1, 0, 6, 0x200f8, 0x11, 0x4003d,
    0xd, 0x12, 2, 0x5005f, 0xc, 0x13, 0x12, 0xa, 0x50041, 0x10, 0x14, 3, 8, 0x3003e, 0x14, 0x13, 0x100fd, 0x10038,
};
// clang-format on

/// The shader copies the first pixel of an image into a buffer. There is no barrier.
void copyPixel(vk::CommandBuffer cmd, vk::ImageView from, const Buffer& to) {
    constexpr auto STAGE = vk::ShaderStageFlagBits::eCompute;
    constexpr auto IMAGE = vk::DescriptorType::eSampledImage;
    constexpr auto BUFFER = vk::DescriptorType::eStorageBuffer;
    const auto device = Gpu::i().device();

    const std::array bindings = {vk::DescriptorSetLayoutBinding{0, IMAGE, 1, STAGE}, vk::DescriptorSetLayoutBinding{1, BUFFER, 1, STAGE}};
    const auto set_layout = unwrap(device.createDescriptorSetLayout({.bindingCount = bindings.size(), .pBindings = bindings.data()}));
    const auto layout = unwrap(device.createPipelineLayout({.setLayoutCount = 1, .pSetLayouts = &set_layout}));
    const auto shader = unwrap(device.createShaderModule({.codeSize = sizeof(SHADER), .pCode = SHADER.data()}));
    const auto pipeline = unwrap(device.createComputePipeline({}, {.stage = {.stage = STAGE, .module = shader, .pName = "main"}, .layout = layout}));

    const std::array sizes = {vk::DescriptorPoolSize{IMAGE, 1}, vk::DescriptorPoolSize{BUFFER, 1}};
    const auto pool = unwrap(device.createDescriptorPool({.maxSets = 1, .poolSizeCount = sizes.size(), .pPoolSizes = sizes.data()}));
    const auto set = unwrap(device.allocateDescriptorSets({.descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &set_layout})).front();
    const vk::DescriptorImageInfo image{.imageView = from, .imageLayout = Image::UPLOADED};
    const vk::DescriptorBufferInfo buffer{.buffer = to.vk(), .range = to.size()};
    const std::array writes = {
        vk::WriteDescriptorSet{.dstSet = set, .dstBinding = 0, .descriptorCount = 1, .descriptorType = IMAGE, .pImageInfo = &image},
        vk::WriteDescriptorSet{.dstSet = set, .dstBinding = 1, .descriptorCount = 1, .descriptorType = BUFFER, .pBufferInfo = &buffer},
    };
    device.updateDescriptorSets(writes, {});

    cmd.bindPipeline(vk::PipelineBindPoint::eCompute, pipeline);
    cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute, layout, 0, set, {});
    cmd.dispatch(1, 1, 1);
    Gpu::i().retire([=] {
        device.destroyDescriptorPool(pool);
        device.destroyPipeline(pipeline);
        device.destroyShaderModule(shader);
        device.destroyPipelineLayout(layout);
        device.destroyDescriptorSetLayout(set_layout);
    });
}

ImageHnd whiteImage() {
    auto ret = unwrap(Gpu::i().upload(ImageCI{.name = "Image", .format = Fmt::RGBA8, .extent = {2, 1}}, Bytes(8, 255)));
    EXPECT_TRUE(Gpu::i().waitUploads(FOREVER).has_value());
    return ret;
}
BufferHnd pixelBuffer() {
    return unwrap(Gpu::i().create(BufferCI{.name = "Pixel", .size = sizeof(vec4f)}));
}
}  // namespace

// A mistake on purpose: without the message nobody would notice a wrong setup of the validation layer.
TEST(Shader, AMissingBarrierBetweenTwoIsNoticed) {
    const auto image = whiteImage();
    const auto pixel = pixelBuffer();
    runFrame([&](GpuFrame& frame) {
        copyPixel(frame.cmd(), image->view(), *pixel);
        copyPixel(frame.cmd(), image->view(), *pixel);
    });
    expectMessage("SYNC-HAZARD-WRITE-AFTER-WRITE");
}

// The shader reads plain images, so there is only a message when this is none.
TEST(Shader, OneLayerCanBeAnArray) {
    const auto image = whiteImage();
    const auto pixel = pixelBuffer();
    runFrame([&](GpuFrame& frame) { copyPixel(frame.cmd(), image->view({.array = true}), *pixel); });
    expectMessage("viewType");
}

TEST(Shader, SeesAPartOfAnImageOnlyInLaterFrames) {
    auto& gpu = Gpu::i();
    const auto image = whiteImage();
    const auto before = pixelBuffer();
    const auto after = pixelBuffer();

    Brake brake;  // The card begins when it has everything, so the validation layer sees each missing barrier.
    const auto stop = brake.wait();
    runFrame([&](GpuFrame& frame) { copyPixel(frame.cmd(), image->view(), *before); }, {&stop, 1});
    ASSERT_TRUE(gpu.upload(*image, {.extent = {1, 1}}, Bytes(4)).has_value());
    waitForSubmits();
    runFrame([&](GpuFrame& frame) { copyPixel(frame.cmd(), image->view(), *after); });
    brake.release();
    expectBytes(*before, toBytes(std::vector(4, 1.0F)));
    expectBytes(*after, toBytes(std::vector(4, 0.0F)));
}
