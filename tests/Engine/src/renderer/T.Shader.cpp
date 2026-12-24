#include <gtest/gtest.h>

#include "mle/renderer/Renderer.h"
#include "mle/renderer/Shader.h"
#include "mle/renderer/ShaderCache.h"

using namespace mle;  // NOLINT

TEST(Shader, LoadVertexShader) {
    auto& cache = Renderer::i().shaderCache();
    const auto& shader = cache.get("i/test.vert");

    EXPECT_EQ(shader.makePipelineShaderStageCreateInfo().stage, vk::ShaderStageFlagBits::eVertex);

    // Check vertex attributes
    const auto& attrs = shader.getVertexAttributes();
    EXPECT_EQ(attrs.size(),
              8);  // ini_pos, ini_size, ini_color, ini_outline_color, ini_texture_offset, ini_texture_size, ini_texture_index, ini_outline_thickness

    EXPECT_EQ(attrs[0].location, 0);
    EXPECT_EQ(attrs[0].format, vk::Format::eR32G32Sfloat);  // ini_pos: vec2
    EXPECT_EQ(attrs[6].location, 6);
    EXPECT_EQ(attrs[6].format, vk::Format::eR32Uint);  // ini_texture_index: uint

    // The memory layout the instance buffers must have.
    constexpr std::array<u32, 8> OFFSETS{0, 8, 16, 32, 48, 56, 64, 68};
    for (usize i = 0; i < OFFSETS.size(); ++i) {
        EXPECT_EQ(attrs[i].offset, OFFSETS.at(i));
    }
    ASSERT_EQ(shader.getVertexBindings().size(), 1);
    EXPECT_EQ(shader.getVertexBindings()[0].stride, 72);
    EXPECT_EQ(Shader::typeSize(Shader::vkFormatToDataType(vk::Format::eR32G32B32Sfloat)), 12);
}

TEST(Shader, LoadFragmentShader) {
    auto& cache = Renderer::i().shaderCache();
    const auto& shader = cache.get("i/test.frag");

    EXPECT_EQ(shader.makePipelineShaderStageCreateInfo().stage, vk::ShaderStageFlagBits::eFragment);

    const auto& sets = shader.mergeDescriptorSets(shader);
    ASSERT_GE(sets.size(), 2);

    // Set 0: texture2D array
    EXPECT_EQ(sets[0].set, 0);
    ASSERT_GE(sets[0].bindings.size(), 1);
    EXPECT_EQ(sets[0].bindings[0].descriptorType, vk::DescriptorType::eSampledImage);

    // Set 1: sampler
    EXPECT_EQ(sets[1].set, 1);
    ASSERT_GE(sets[1].bindings.size(), 1);
    EXPECT_EQ(sets[1].bindings[0].descriptorType, vk::DescriptorType::eSampler);
}

TEST(Shader, VertexAndFragmentMergeDescriptorSets) {
    auto& cache = Renderer::i().shaderCache();
    const auto& vert = cache.get("i/test.vert");
    const auto& frag = cache.get("i/test.frag");

    auto merged = vert.mergeDescriptorSets(frag);

    EXPECT_EQ(merged.size(), 2);
    EXPECT_EQ(merged[0].set, 0);
    EXPECT_EQ(merged[1].set, 1);
}

TEST(Shader, DescriptorSetBindingMerge) {
    auto& cache = Renderer::i().shaderCache();
    const auto& frag = cache.get("i/test.frag");
    const auto& frag2 = cache.get("i/test.frag");

    auto merged = frag.mergeDescriptorSets(frag2);
    EXPECT_EQ(merged.size(), frag.getDescriptorSets().size());
    for (size_t i = 0; i < merged.size(); ++i) {
        EXPECT_EQ(merged[i].set, frag.getDescriptorSets()[i].set);
        EXPECT_EQ(merged[i].bindings.size(), frag.getDescriptorSets()[i].bindings.size());
    }
}

TEST(Shader, MergeCombinesStagesOfSharedBindings) {
    const auto binding = [](u32 index, vk::ShaderStageFlags stage) {
        return vk::DescriptorSetLayoutBinding{index, vk::DescriptorType::eUniformBuffer, 1, stage};
    };
    Shader::DescriptorSet a{.bindings = {binding(1, vk::ShaderStageFlagBits::eVertex)}, .set = 0};
    const Shader::DescriptorSet b{.bindings = {binding(0, vk::ShaderStageFlagBits::eFragment), binding(1, vk::ShaderStageFlagBits::eFragment)}, .set = 0};

    Shader::mergeSetBindings(a, b);

    ASSERT_EQ(a.bindings.size(), 2);
    EXPECT_EQ(a.bindings[0], b.bindings[0]);
    EXPECT_EQ(a.bindings[1], binding(1, vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment));
}

TEST(Shader, StageFromExtension) {
    using mle::Shader;
    EXPECT_EQ(Shader::stageFromExtension("shader.vert.spv"), vk::ShaderStageFlagBits::eVertex);
    EXPECT_EQ(Shader::stageFromExtension("shader.frag.spv"), vk::ShaderStageFlagBits::eFragment);
    EXPECT_EQ(Shader::stageFromExtension("shader.comp.spv"), vk::ShaderStageFlagBits::eCompute);
}

TEST(Shader, ReflectionWithUBO) {
    auto& cache = Renderer::i().shaderCache();
    const auto& shader = cache.get("mle/scene/light.frag");

    const auto& descriptors = shader.getDescriptors();

    // Verify "GlobalUniforms"
    auto it = descriptors.find("GlobalUniforms");
    ASSERT_NE(it, descriptors.end());
    EXPECT_EQ(it->second.set, 0);
    EXPECT_EQ(it->second.binding, 4);

    const auto& members = it->second.members;

    auto m_it = members.find("view");
    ASSERT_NE(m_it, members.end());
    EXPECT_EQ(m_it->second.offset, 0);
    EXPECT_EQ(m_it->second.type, Shader::DataType::MAT4);

    m_it = members.find("proj");
    ASSERT_NE(m_it, members.end());
    EXPECT_EQ(m_it->second.offset, 64);
    EXPECT_EQ(m_it->second.type, Shader::DataType::MAT4);

    m_it = members.find("sun_direction");
    ASSERT_NE(m_it, members.end());
    EXPECT_EQ(m_it->second.offset, 320);
    EXPECT_EQ(m_it->second.type, Shader::DataType::VEC3);

    m_it = members.find("sun_intensity");
    ASSERT_NE(m_it, members.end());
    EXPECT_EQ(m_it->second.offset, 368);
    EXPECT_EQ(m_it->second.type, Shader::DataType::FLOAT);

    // Verify top-level descriptors
    it = descriptors.find("in_albedo");
    ASSERT_NE(it, descriptors.end());
    EXPECT_EQ(it->second.set, 0);
    EXPECT_EQ(it->second.binding, 0);
    EXPECT_EQ(it->second.type, vk::DescriptorType::eCombinedImageSampler);
}
