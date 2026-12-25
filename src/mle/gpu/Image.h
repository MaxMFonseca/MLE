#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "Format.h"
#include "Types.h"
#include "mle/utils/Flags.h"

namespace mle {
/// What shaders do with an image besides reading it. TARGET: draw into it, as a color or depth target. STORAGE: write single pixels.
MLE_FLAGS_BEGIN(ImageUse, u8)
MLE_FLAG(ImageUse, TARGET)
MLE_FLAG(ImageUse, STORAGE)
MLE_FLAGS_END(ImageUse);

struct ImageCI {
    std::string name;  ///< For debuggers, bug reports and error messages.
    Fmt format = Fmt::UNDEFINED;
    vec2u extent{};
    u32 mips = 1;  ///< mipCount(extent) for all of them.
    u32 layers = 1;
    bool cube = false;    ///< The layers are the 6 sides of a cube: +X, -X, +Y, -Y, +Z, -Z.
    ImageUseFlags use{};  ///< Shaders can read every image, and copies from and to it always work.
};

/// Some mips and layers of an image.
struct ImageRange {
    u32 mip = 0;
    u32 mips = ALL;
    u32 layer = 0;
    u32 layers = ALL;
    bool array = false;  ///< For shaders that read an array, whatever the view would be without this.

    bool operator==(const ImageRange&) const = default;
};

/// Pixels in memory of the card.
///
/// It can be destroyed at any time and on any thread: the memory stays until the card has finished the frames that use it.
class Image final {
  public:
    MLE_NO_COPY_MOVE(Image)
    ~Image();

    /// The layout after an upload, and the one for everything that only reads: shaders, and depth that is tested at the same time.
    /// One without an upload starts as eUndefined. The image does not know its layout: whoever records the commands does. Uploads into parts
    /// of an image expect this layout and leave it like that.
    static constexpr auto UPLOADED = vk::ImageLayout::eReadOnlyOptimal;

    [[nodiscard]] const std::string& name() const { return ci_.name; }
    [[nodiscard]] Fmt format() const { return ci_.format; }
    [[nodiscard]] vec2u extent(u32 mip = 0) const { return mipExtent(ci_.extent, mip); }
    [[nodiscard]] u32 mips() const { return ci_.mips; }
    [[nodiscard]] u32 layers() const { return ci_.layers; }
    [[nodiscard]] ImageUseFlags use() const { return ci_.use; }
    [[nodiscard]] vk::Image vk() const { return image_; }

    /// A view of the whole image or a part. It lives as long as the image, and asking again is cheap. Any thread.
    /// All 6 sides of a cube make a cube, one layer makes a plain image, and more make an array.
    [[nodiscard]] vk::ImageView view(const ImageRange& range = {}) const;

    // Numbers for mle/shaders/heap.glsl. They belong to the image for as long as it lives, and asking again is cheap. Any thread. The
    // validation layer does not see it when the layout is another one than said here.

    /// For shaders that read the image or a part of it. 0, the missing picture, until it is ready(). The layout has to be UPLOADED.
    [[nodiscard]] TexId tex(const ImageRange& range = {}) const;
    /// For compute shaders that write one mip of one layer. Only with ImageUse::STORAGE. The layout has to be eGeneral.
    [[nodiscard]] ImgId img(u32 mip = 0, u32 layer = 0) const;

    /// The first upload has arrived. Changes only in Gpu::beginFrame(). Without an upload it is always true.
    [[nodiscard]] bool ready() const;
    /// It has pixels from an upload or a frame graph. Between frames it is in the layout UPLOADED then, and before that in eUndefined.
    /// Render thread.
    [[nodiscard]] bool filled() const { return filled_; }

  private:
    friend class Gpu;
    friend class Graph;
    friend class Swapchain;
    friend class Uploader;

    static Expected<std::unique_ptr<Image>> create(const ImageCI& ci);

    explicit Image(const ImageCI& ci) :
        ci_(ci) {}

    /// Uploads may use the transfer queue.
    [[nodiscard]] bool shared() const;

    struct View {
        ImageRange range;
        vk::ImageView vk;
        TexId missing = 0;  // What shaders see with its number when the image is gone
        TexId tex = 0;      // 0: nobody has asked for one.
        ImgId img = 0;
    };
    /// Needs the lock.
    View& findView(ImageRange range) const;

  private:
    ImageCI ci_;
    vk::Image image_;
    VmaAllocation allocation_ = nullptr;  // Null when the image belongs to somebody else.

    mutable std::mutex views_mutex_;
    mutable std::vector<View> views_;

    bool filled_ = false;
    UploadId first_upload_;
    std::atomic<u64> last_upload_ = 0;  // Still writes to it
};
using ImageHnd = std::unique_ptr<Image>;
}  // namespace mle
