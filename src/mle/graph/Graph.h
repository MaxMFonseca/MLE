#pragma once

#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <new>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

#include "Cache.h"
#include "mle/gpu/Commands.h"
#include "mle/gpu/Frame.h"

namespace mle {
template <PassKind KIND>
class PassBuilder;

/// An image of a graph, or a part of one. A small value that is good until the graph has run.
class GraphImage final {
  public:
    GraphImage() = default;

    // Parts of a part count from its beginning: image.mips(2, 3).mip(0) is mip 2 of the image.
    [[nodiscard]] GraphImage mip(u32 mip) const { return mips(mip, 1); }
    [[nodiscard]] GraphImage mips(u32 first, u32 count) const;
    [[nodiscard]] GraphImage layer(u32 layer) const;
    /// For shaders this is an array, also with one layer.
    [[nodiscard]] GraphImage layers(u32 first, u32 count) const;

    /// Size of the first mip
    [[nodiscard]] vec2u extent() const { return mipExtent(ci_.extent, range_.mip); }
    [[nodiscard]] Fmt format() const { return ci_.format; }
    /// In the whole image, never with ALL
    [[nodiscard]] const ImageRange& range() const { return range_; }

  private:
    friend class Graph;
    friend class Pass;
    GraphImage(u32 graph, u32 index, const GraphDesc::Resource& resource) :
        name_(resource.name),
        graph_(graph),
        index_(index),
        ci_(resource.image),
        range_({.mips = ci_.mips, .layers = ci_.layers}) {}

    /// For messages
    [[nodiscard]] std::string text() const { return GraphDesc::nameOf({.name = name_, .image = ci_}, range_); }

    const char* name_ = "";
    u32 graph_ = 0;
    u32 index_ = 0;
    GraphImageCI ci_;
    ImageRange range_{.mips = 0, .layers = 0};
};

/// The same for a buffer, but always all of it.
class GraphBuffer final {
  public:
    GraphBuffer() = default;

    [[nodiscard]] u64 size() const { return size_; }

  private:
    friend class Graph;
    friend class Pass;
    GraphBuffer(u32 graph, u32 index, const GraphDesc::Resource& resource) :
        name_(resource.name),
        graph_(graph),
        index_(index),
        size_(resource.bytes) {}

    // Like those of an image, so the same code works for both.
    [[nodiscard]] static ImageRange range() { return {.mips = 1, .layers = 1}; }
    [[nodiscard]] std::string text() const { return name_; }

    const char* name_ = "";
    u32 graph_ = 0;
    u32 index_ = 0;
    u64 size_ = 0;
};

struct GraphHistoryCI {
    Fmt format = Fmt::UNDEFINED;
    vec2u extent{};
    u32 mips = 1;
    u32 layers = 1;
    vec4f clear{};  ///< What prev has when prev_valid is false, in linear numbers. The depth is in x.
};
/// An image that remembers the last frame
struct GraphHistory {
    GraphImage prev{};        ///< What cur was in the frame before this one. Only for reading.
    GraphImage cur{};         ///< At first it has nothing useful in it.
    bool prev_valid = false;  ///< False in the first frame, with a new size, and when the frame before this one did not draw it.
};

/// What the function of a pass gets, to record its commands: everything of Commands, and what is behind the images and buffers of the graph.
///
/// p.bind(threshold_, {.src = p.tex(scene), .threshold = 1.0F});
/// p.draw(3);
/// p.dispatch(hiz_, {.src = p.tex(src), .dst = p.img(dst)}, p.groups(dst));
///
/// At first viewport and scissor are the whole target. Every pass has to bind what it needs, view() too, because those before it may be left
/// out. Everything here that takes something of the graph ends the program when the pass did not declare it.
class Pass final : public Commands {
  public:
    // For the structs that shaders get

    /// After sample() or depthRead(). Several layers are an array.
    [[nodiscard]] TexId tex(const GraphImage& image) const;
    /// After write() or readWrite(), for one mip of one layer
    [[nodiscard]] ImgId img(const GraphImage& image) const;
    /// After read(), write() or readWrite()
    [[nodiscard]] vk::DeviceAddress addr(const GraphBuffer& buffer) const;

    /// So many work groups that the shader runs once for each of these pixels, whatever size its groups have.
    struct Groups {
        vec2u pixels{};
    };
    [[nodiscard]] static Groups groups(const GraphImage& image) { return {image.extent()}; }

    using Commands::dispatch;
    template <typename PC>
    void dispatch(const ComputePipeline<PC>& pipeline, const std::type_identity_t<PC>& constants, const Groups& groups) {
        bind(pipeline, constants);
        dispatchPixels(groups.pixels);
    }
    template <typename PC>
    void dispatch(const ComputePipeline<PC>& pipeline, const std::type_identity_t<PC>& constants, const vec3u& groups) {
        bind(pipeline, constants);
        dispatch(groups);
    }

    // After indirect() and index(). Those of Commands are for the memory of a frame.

    using Commands::dispatchIndirect;
    using Commands::drawIndexedIndirect;
    using Commands::drawIndirect;
    using Commands::indices;
    void dispatchIndirect(const GraphBuffer& buffer, u64 offset = 0);
    void drawIndirect(const GraphBuffer& buffer, u64 offset, u32 draws);
    void drawIndexedIndirect(const GraphBuffer& buffer, u64 offset, u32 draws);
    void indices(const GraphBuffer& buffer, u64 offset = 0, vk::IndexType type = vk::IndexType::eUint32);

    // For copies and everything else. An image is in the layout eTransferSrcOptimal after from(), and in eTransferDstOptimal after to().

    [[nodiscard]] const Image& image(const GraphImage& image) const;
    [[nodiscard]] const Buffer& buffer(const GraphBuffer& buffer) const;

  private:
    friend class Graph;
    Pass(const GraphCache& cache, const GraphDesc::PassDesc& desc, vk::CommandBuffer cmd) :
        Commands(cmd),
        cache_(cache),
        desc_(desc) {}

    /// What is behind something that the pass uses in one of these ways. `functions` are the names of them, for the message.
    template <typename Handle>
    [[nodiscard]] const GraphCache::Real& real(const Handle& handle, std::initializer_list<GraphAccess> accesses, const char* functions) const;

  private:
    const GraphCache& cache_;
    const GraphDesc::PassDesc& desc_;
};

/// Everything the graphics card does in a frame, as passes that say what they read and write. Built new for each frame, run, and forgotten.
///
/// Graph g{gpu.frame(), cache};
/// const auto scene = g.image("Scene", {.format = Fmt::RGBA16F, .extent = size});
/// const auto bloom = g.image("Bloom", {.format = Fmt::R11G11B10F, .extent = size / 4U, .mips = 5});
/// ...
/// g.graphics("Bloom.Threshold").sample(scene).color(bloom.mip(0), Discard{}).run([=, this](Pass& p) { ... });
/// ...
/// g.show(scene_ldr);
/// g.execute();
///
/// Passes run in the order in which they are declared. Those whose results nobody uses do not run: the window, imported images and buffers,
/// histories and keep() count as used. Memory, barriers, begin and end of drawing, viewport, scissor, labels and times come by themselves. Render thread.
class Graph final {
  public:
    MLE_NO_COPY_MOVE(Graph)

    /// Only one at a time can use a cache.
    Graph(GpuFrame& frame, GraphCache& cache);
    /// Without execute() nothing has happened.
    ~Graph();

    // For this frame only. At first they have nothing useful in them. Names are for debuggers, messages and the profiler.

    GraphImage image(Literal name, const GraphImageCI& ci);
    GraphBuffer buffer(Literal name, u64 size);

    // Things that stay. They have to be ready(), and have to exist until execute().

    /// Between frames it is in the layout Image::UPLOADED. A pass can only read it when it is filled(), or when a pass before has written it.
    /// Another layout is for the picture of a window: what was in it is lost, and it ends in that layout.
    GraphImage import(Image& image, vk::ImageLayout after = Image::UPLOADED);
    /// With .readback the CPU can read it when the GpuPoint of the frame is over.
    GraphBuffer import(Buffer& buffer);
    /// The name connects it with the last frame.
    GraphHistory history(Literal name, const GraphHistoryCI& ci);

    // Passes: see PassBuilder. Several with the same name and a number are one line in the profiler, like g.compute("HiZ", mip).

    PassBuilder<PassKind::GRAPHICS> graphics(Literal name, u32 number = NO_INDEX);
    PassBuilder<PassKind::COMPUTE> compute(Literal name, u32 number = NO_INDEX);
    PassBuilder<PassKind::COPY> copy(Literal name, u32 number = NO_INDEX);

    // Ready-made ones for all mips and layers. The images need the same format and size. Pixels in a buffer have the order of imageBytes().

    void copy(const GraphImage& from, const GraphImage& to);
    void copy(const GraphImage& from, const GraphBuffer& to);
    /// The picture of the window: one mip of one layer, in any color format and any size. Nothing happens when the window has no picture now, so
    /// passes that only draw for it do not run. For developers, the setting graph.show shows another image instead.
    void show(const GraphImage& image);

    /// Records everything into the frame. Only once.
    void execute();

  private:
    template <PassKind KIND>
    friend class PassBuilder;

    /// Handle is GraphImage or GraphBuffer.
    template <typename Handle>
    Handle add(const GraphDesc::Resource& resource, const GraphCache::Real& behind);
    void clear(const GraphImage& image, const vec4f& value);

    u32 addPass(PassKind kind, Literal name, u32 number);
    /// The pass that is being declared
    GraphDesc::PassDesc& open(u32 pass);
    void use(u32 pass, const GraphImage& image, GraphAccess access, const GraphLoad& load = {});
    void use(u32 pass, const GraphBuffer& buffer, GraphAccess access);
    void overlap(u32 pass);
    /// What graph.show asks for, in this size, or the finished picture when it asks for nothing.
    GraphImage chosen(const GraphImage& finished, vec2u extent);

    void record();
    void barrier(std::span<const GraphPlan::Barrier> barriers);
    /// False when the pass draws into nothing.
    bool beginRendering(const GraphDesc::PassDesc& pass);
    /// What the next frame has to know
    void remember();

  private:
    GpuFrame& frame_;
    GraphCache& cache_;
    u32 number_;
    bool executed_ = false;
};

/// A pass while it is declared: first what it uses, then what it does. Finish it before the next one.
template <PassKind KIND>
class PassBuilder final {
    static constexpr bool DRAWS = KIND == PassKind::GRAPHICS;
    static constexpr bool COMPUTES = KIND == PassKind::COMPUTE;
    static constexpr bool COPIES = KIND == PassKind::COPY;

  public:
    // For shaders. Those that draw only read.

    /// Reads an image, with a sampler or pixel by pixel.
    PassBuilder& sample(const GraphImage& image) { return add<!COPIES>(image, GraphAccess::SAMPLE); }
    PassBuilder& read(const GraphBuffer& buffer) { return add<!COPIES>(buffer, GraphAccess::READ); }
    /// Writes pixels of an image. What it leaves out stays as it was.
    PassBuilder& write(const GraphImage& image) { return add<COMPUTES>(image, GraphAccess::WRITE); }
    PassBuilder& write(const GraphBuffer& buffer) { return add<COMPUTES>(buffer, GraphAccess::WRITE); }
    /// The shader needs to know the format of an image for this: mleLoad() in mle/shaders/heap.glsl.
    PassBuilder& readWrite(const GraphImage& image) { return add<COMPUTES>(image, GraphAccess::READ_WRITE); }
    PassBuilder& readWrite(const GraphBuffer& buffer) { return add<COMPUTES>(buffer, GraphAccess::READ_WRITE); }

    /// It has the numbers for indirect draws and dispatches.
    PassBuilder& indirect(const GraphBuffer& buffer) { return add<!COPIES>(buffer, GraphAccess::INDIRECT); }
    PassBuilder& index(const GraphBuffer& buffer) { return add<DRAWS>(buffer, GraphAccess::INDEX); }

    // Targets, with Clear{color}, Keep{} or Discard{}: one mip of one layer, and all of a pass with the same size. It needs at least one.

    PassBuilder& color(const GraphImage& image, const GraphLoad& load) { return add<DRAWS>(image, GraphAccess::COLOR, load); }
    PassBuilder& depth(const GraphImage& image, const GraphLoad& load) { return add<DRAWS>(image, GraphAccess::DEPTH, load); }
    /// Only tests against it. The shaders may read it as well.
    PassBuilder& depthRead(const GraphImage& image) { return add<DRAWS>(image, GraphAccess::DEPTH_READ, Keep{}); }

    // For commands that copy, blit and clear

    PassBuilder& from(const GraphImage& image) { return add<COPIES>(image, GraphAccess::FROM); }
    PassBuilder& from(const GraphBuffer& buffer) { return add<COPIES>(buffer, GraphAccess::FROM); }
    /// What it leaves out stays as it was.
    PassBuilder& to(const GraphImage& image) { return add<COPIES>(image, GraphAccess::TO); }
    PassBuilder& to(const GraphBuffer& buffer) { return add<COPIES>(buffer, GraphAccess::TO); }

    /// Runs also when nobody uses what it writes.
    PassBuilder& keep() {
        graph_->open(pass_).keep = true;
        return *this;
    }
    /// Passes in a row that have the same name and all say this can run at the same time, although their shaders write the same image or
    /// buffer: to different places.
    PassBuilder& overlap() {
        graph_->overlap(pass_);
        return *this;
    }

    /// The end of the declaration. The function gets a Pass& in execute(), or never when nobody uses what the pass writes. What it refers to
    /// has to be there until then, so capture the images and buffers of the graph by value. A pass that only clears its targets needs none.
    template <typename F>
        requires std::invocable<std::decay_t<F>&, Pass&>
    void run(F&& function) {
        using Function = std::decay_t<F>;
        static_assert(alignof(Function) <= alignof(std::max_align_t));
        auto& pass = graph_->open(pass_);
        pass.function = new (graph_->cache_.functions_.alloc(sizeof(Function), alignof(Function))) Function(std::forward<F>(function));
        pass.call = [](void* f, Pass& p) { (*as<Function*>(f))(p); };
        pass.destroy = [](void* f) { as<Function*>(f)->~Function(); };
    }

  private:
    friend class Graph;
    PassBuilder(Graph& graph, u32 pass) :
        graph_(&graph),
        pass_(pass) {}

    template <bool ALLOWED, typename Handle, typename... Load>
    PassBuilder& add(const Handle& handle, GraphAccess access, const Load&... load) {
        static_assert(ALLOWED, "graphics(), compute() and copy() passes can do different things, and this is not one of them");
        graph_->use(pass_, handle, access, load...);
        return *this;
    }

  private:
    Graph* graph_;
    u32 pass_;
};
}  // namespace mle
