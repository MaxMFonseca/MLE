#pragma once

#include <array>
#include <deque>
#include <mutex>
#include <vector>

#include "Image.h"

namespace mle {
/// What all shaders get: every image by its number, the samplers, the data of a view, and push constants. So all pipelines have the same
/// layout, and nothing has to be bound for a single draw. The other side of it is mle/shaders/heap.glsl.
class Heap final {
  public:
    MLE_NO_COPY_MOVE(Heap)

    static constexpr u32 MAX_NUMBERS = 32'768;     ///< For reading, and as many for writing. Card.cpp asks for cards that can have twice as many.
    static constexpr u32 MAX_PUSH_BYTES = 128;     ///< Several cards have no more.
    static constexpr u64 MAX_VIEW_BYTES = 16'384;  ///< Every card has this much.
    static constexpr auto STAGES = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment | vk::ShaderStageFlagBits::eCompute;

    /// Everything else in Gpu has to work already.
    Heap();
    ~Heap();

    [[nodiscard]] vk::PipelineLayout layout() const { return layout_; }
    /// Set 0. Set 1 has the data of a view.
    [[nodiscard]] vk::DescriptorSet images() const { return images_; }

    // For Image::tex() and Image::img(). Any thread.

    enum class Use : u8 {
        READ,   ///< TexId
        WRITE,  ///< ImgId
    };
    /// The number of a view, or 0 when none is left. Then the log says so.
    [[nodiscard]] u32 add(Use use, vk::ImageView view);
    /// Only when the card has finished everything that could use the number. Whoever still has it gets one of the pictures for number 0 from
    /// now on: MLE_MISSING and so on, or MLE_MISSING_IMG and so on for writing.
    void remove(Use use, u32 number, u32 missing = 0);

    // For GpuFrame. Render thread.

    [[nodiscard]] vk::DescriptorSet createViewSet(vk::Buffer buffer) const;
    void destroyViewSet(vk::DescriptorSet set) const;

  private:
    void createSamplers();
    void createSets();
    void createMissing();
    void write(Use use, u32 first, u32 count, vk::ImageView view) const;

  private:
    vk::Device device_;
    std::vector<vk::Sampler> samplers_;
    vk::DescriptorSetLayout images_layout_;
    vk::DescriptorSetLayout view_layout_;
    vk::PipelineLayout layout_;
    vk::DescriptorPool pool_;
    vk::DescriptorSet images_;

    std::vector<ImageHnd> pictures_;                     // For number 0
    std::array<std::vector<vk::ImageView>, 2> missing_;  // For each Use. The places are MLE_MISSING and MLE_MISSING_IMG and so on.

    std::mutex mutex_;
    std::array<std::deque<u32>, 2> free_;  // Those that are free for the longest time come first, so a number that is used too long does little harm.
};
}  // namespace mle
