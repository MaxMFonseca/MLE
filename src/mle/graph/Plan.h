#pragma once

#include <span>
#include <string>
#include <variant>
#include <vector>

#include "mle/gpu/Image.h"
#include "mle/utils/String.h"

namespace mle {
class Pass;

/// "There is none", for indices and numbers.
constexpr u32 NO_INDEX = max<u32>();

struct GraphImageCI {
    Fmt format = Fmt::UNDEFINED;
    vec2u extent{};  ///< The graph makes it larger when it has no space for a pixel or for the mips, so size / 4U works in a tiny window too.
    u32 mips = 1;
    u32 layers = 1;

    bool operator==(const GraphImageCI&) const = default;
};

// What an image has when a pass begins to draw into it.
struct Discard {};  ///< Nothing that makes sense: the pass draws every pixel.
struct Keep {};     ///< What was there before.
struct Clear {
    vec4f value{};  ///< One color everywhere, in linear numbers. The depth is in x.
};
using GraphLoad = std::variant<Discard, Keep, Clear>;

enum class PassKind : u8 { GRAPHICS, COMPUTE, COPY };

/// What a pass does with an image or a buffer. PassBuilder has a function for each of them and explains it.
enum class GraphAccess : u8 { SAMPLE, READ, WRITE, READ_WRITE, INDIRECT, INDEX, COLOR, DEPTH, DEPTH_READ, FROM, TO };

/// What was said about a frame. GraphPlan and GraphChecker read it, each on its own.
struct GraphDesc {
    struct Resource {
        const char* name = "";
        GraphImageCI image{};  // A buffer has no format, one mip and one layer.
        u64 bytes = 0;         // Of a buffer

        bool external = false;                    // It lives longer than the frame, and is needed after it.
        bool filled = false;                      // An external one has content already. An image is in the layout UPLOADED then.
        vk::ImageLayout after = Image::UPLOADED;  // Of an external image, when the frame is over
        bool readback = false;                    // The CPU reads the external buffer afterwards.

        u32 first_part = 0;  // Every mip of every layer is a part, and all parts of a graph are counted. Set by add().

        [[nodiscard]] bool isImage() const { return image.format != Fmt::UNDEFINED; }
        [[nodiscard]] u32 parts() const { return image.mips * image.layers; }
    };
    struct Use {
        u32 resource = 0;
        GraphAccess access{};
        ImageRange range{.mips = 1, .layers = 1};  // Never with ALL
        GraphLoad load{};                          // Of COLOR and DEPTH
    };
    struct PassDesc {
        Literal name = "";
        u32 number = NO_INDEX;
        PassKind kind{};
        bool keep = false;
        u32 overlap = NO_INDEX;  // The first one of the passes in a row that may overlap with this one, or itself
        u32 first_use = 0;
        u32 use_count = 0;

        void* function = nullptr;  // What the caller gave to run()
        void (*call)(void* function, Pass& pass) = nullptr;
        void (*destroy)(void* function) = nullptr;
    };

    std::vector<Resource> resources;
    std::vector<Use> uses;  // One pass after the other
    std::vector<PassDesc> passes;
    u32 parts = 0;

    /// Returns its index.
    u32 add(Resource resource);
    void clear();

    [[nodiscard]] std::span<const Use> usesOf(const PassDesc& pass) const { return std::span{uses}.subspan(pass.first_use, pass.use_count); }

    // For messages: "RC.Merge 3" and "Bloom mip 2"
    [[nodiscard]] static std::string nameOf(const PassDesc& pass);
    [[nodiscard]] static std::string nameOf(const Resource& resource, const ImageRange& range);
};

/// Decides what the card has to do for a GraphDesc. Pure calculation without a Vulkan call.
///
/// - Passes whose results nobody uses are left out. The others stay in their order.
/// - Temporary images and buffers of the same kind share a real one when they are not needed at the same time.
/// - Every part of an image has a state of its own. Between a write and the next one there is one barrier for all who read, unless they need
///   different layouts: copies do, sampling and depth tests do not.
/// - What an image needs before its first use happens at the start of the frame, together with the one big barrier for the frame before.
class GraphPlan final {
  public:
    struct Scope {
        vk::PipelineStageFlags2 stages{};
        vk::AccessFlags2 access{};

        bool operator==(const Scope&) const = default;
    };
    struct Barrier {
        u32 slot = NO_INDEX;  ///< Which image. Without one it is for all buffers.
        ImageRange range{};
        Scope src{};
        Scope dst{};
        vk::ImageLayout from = vk::ImageLayout::eUndefined;
        vk::ImageLayout to = vk::ImageLayout::eUndefined;
    };
    /// A real image or buffer
    struct Slot {
        u32 resource = 0;     ///< The first one in it, which says what it looks like
        ImageUseFlags use{};  ///< What the image has to be made for
        u32 last_step = 0;
    };

    /// Ends the program with a message when a pass reads what nobody has written, or uses something twice while it writes it.
    void build(const GraphDesc& desc);

    std::vector<u32> steps;    ///< The passes that run
    std::vector<Slot> slots;   ///< Everything that has to exist for them
    std::vector<u32> slot_of;  ///< For each resource. NO_INDEX when no pass that runs uses it.
    std::vector<u8> stored;    ///< For each use as a target: somebody needs the pixels later.

    // Each of these is one call.
    [[nodiscard]] std::span<const Barrier> barriersAtStart() const { return batch(0); }
    [[nodiscard]] std::span<const Barrier> barriersBefore(u32 step) const { return batch(step + 1); }
    [[nodiscard]] std::span<const Barrier> barriersAtEnd() const { return batch(as<u32>(steps.size()) + 1); }

    /// Every part of an external image has content when the frame is over.
    [[nodiscard]] bool isFilled(const GraphDesc& desc, u32 resource) const;

    /// All of it, to read
    [[nodiscard]] std::string toText(const GraphDesc& desc) const;

  private:
    /// From the first step that uses a resource to the last one
    struct Life {
        u32 first = NO_INDEX;
        u32 last = 0;
        ImageUseFlags use{};
    };
    struct Part {
        u32 resource = NO_INDEX;  // Whose content it has
        bool filled = false;      // It has some.
        vk::ImageLayout layout = vk::ImageLayout::eUndefined;
        Scope scope{};           // All uses since the last change
        u32 change = NO_INDEX;   // The one before them
        u32 step = NO_INDEX;     // Of the last use
        bool wrote = false;      // The last use did.
        u32 overlap = NO_INDEX;  // All uses since the change are writes of this row of passes, which may overlap.
    };
    /// A barrier for one part. Neighbours that are the same become one.
    struct Change {
        u32 batch = 0;
        Barrier barrier{};
    };

    [[nodiscard]] std::span<const Barrier> batch(u32 index) const {
        return std::span{barriers_}.subspan(batches_[index], batches_[index + 1] - batches_[index]);
    }

    void leaveOut(const GraphDesc& desc);
    void share(const GraphDesc& desc);
    void synchronize(const GraphDesc& desc);
    void change(const GraphDesc& desc, u32 step, const GraphDesc::Use& use);
    void changeBack(const GraphDesc& desc);
    void join();
    void add(Barrier barrier);

  private:
    std::vector<Barrier> barriers_;
    std::vector<u32> batches_;  // Where each one begins, and the end of the last one

    std::vector<u8> needed_;  // For each part: a later pass reads it.
    std::vector<Life> lives_;
    std::vector<Part> parts_;  // Of the slots. They have the places of their first resource.
    std::vector<Change> changes_;
};
}  // namespace mle
