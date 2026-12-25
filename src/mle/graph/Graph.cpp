#include "Graph.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
#include <vulkan/vulkan_format_traits.hpp>

#include "mle/core/CVar.h"
#include "mle/core/ConCmd.h"
#include "mle/core/Logger.h"
#include "mle/core/Threads.h"
#include "mle/gpu/Gpu.h"
#include "mle/shaders/show.h"

namespace mle {
namespace {
constexpr usize MAX_COLORS = 8;
constexpr u32 MAX_MIPS = 16;

// Not in GraphCache, because the console can only have one of each name.
CVar<bool> check_setting_{"graph.check", IS_DEBUG_BUILD, "Checks the barriers of every frame, which nothing else does"};
constexpr std::string_view SHOW_NOTHING = "off";
CVar<std::string> show_setting_{"graph.show", std::string{SHOW_NOTHING},
                                "Shows an image of the frame instead of the finished picture: <name>[:mip[:layer]] or off"};
CVar<f32> show_scale_setting_{"graph.show_scale", 1.0F, "For graph.show: less than 1 makes bright images darker, and more makes dark ones brighter"};
std::atomic<bool> dump_ = false;
std::atomic<u32> graphs_ = 0;  // So far, of all caches. A handle only works in the graph that it comes from.
ConCmd dump_cmd_{"graph.dump", "Writes the next frame into the log: passes, images, how long they are needed, and barriers",
                 [](const ConArgs&) { dump_ = true; }};

bool isDepth(Fmt format) {
    return fmtInfo(format).aspect == vk::ImageAspectFlagBits::eDepth;
}
bool isTarget(GraphAccess access) {
    return access == GraphAccess::COLOR || access == GraphAccess::DEPTH || access == GraphAccess::DEPTH_READ;
}

vk::ClearValue clearValue(Fmt format, const vec4f& v) {
    if (isDepth(format)) {
        return {.depthStencil = {.depth = v.x}};
    }
    if (fmtInfo(format).integer) {
        // The largest u32 becomes a float that is larger than all of them.
        const auto whole = [](f32 f) { return as<u32>(std::clamp(as<f64>(f), 0.0, as<f64>(max<u32>()))); };
        return {.color = {.uint32 = std::array{whole(v.x), whole(v.y), whole(v.z), whole(v.w)}}};
    }
    return {.color = {.float32 = std::array{v.x, v.y, v.z, v.w}}};
}

GraphImageCI largeEnough(GraphImageCI ci) {
    const u32 for_mips = 1U << (std::clamp(ci.mips, 1U, MAX_MIPS) - 1);
    ci.extent = glm::max(ci.extent, ci.mips > mipCount(ci.extent) ? for_mips : 1U);
    return ci;
}

bool contains(const ImageRange& all, const ImageRange& part) {
    return part.mip >= all.mip && part.mip + part.mips <= all.mip + all.mips && part.layer >= all.layer && part.layer + part.layers <= all.layer + all.layers;
}
/// One mip of one layer, for a copy. Both count from the beginning of the range.
ImagePart partOf(const ImageRange& range, u32 mip, u32 layer) {
    return {.mip = range.mip + mip, .layer = range.layer + layer};
}
}  // namespace

GraphImage GraphImage::mips(u32 first, u32 count) const {
    MLE_CHECK(count > 0 && first < range_.mips && count <= range_.mips - first, "'{}' has {} mips here, and not {} from {} on", name_, range_.mips, count,
              first);
    auto ret = *this;
    ret.range_.mip += first;
    ret.range_.mips = count;
    return ret;
}

GraphImage GraphImage::layers(u32 first, u32 count) const {
    MLE_CHECK(count > 0 && first < range_.layers && count <= range_.layers - first, "'{}' has {} layers here, and not {} from {} on", name_, range_.layers,
              count, first);
    auto ret = *this;
    ret.range_.layer += first;
    ret.range_.layers = count;
    ret.range_.array = true;
    return ret;
}

GraphImage GraphImage::layer(u32 layer) const {
    auto ret = layers(layer, 1);
    ret.range_.array = false;
    return ret;
}

template <typename Handle>
const GraphCache::Real& Pass::real(const Handle& handle, std::initializer_list<GraphAccess> accesses, const char* functions) const {
    const auto fits = [&](const GraphDesc::Use& use) {
        const bool as_wanted = accesses.size() == 0 || std::ranges::contains(accesses, use.access);
        return use.resource == handle.index_ && as_wanted && contains(use.range, handle.range());
    };
    const bool declared = handle.graph_ == cache_.graph_ && std::ranges::any_of(cache_.desc_.usesOf(desc_), fits);
    MLE_CHECK(declared, "pass '{}' uses '{}', but {} is missing before run()", GraphDesc::nameOf(desc_), handle.text(), functions);
    return cache_.real_[cache_.plan_.slot_of[handle.index_]];
}

TexId Pass::tex(const GraphImage& image) const {
    return real(image, {GraphAccess::SAMPLE, GraphAccess::DEPTH_READ}, "sample() or depthRead()").image->tex(image.range_);
}

ImgId Pass::img(const GraphImage& image) const {
    const auto& behind = real(image, {GraphAccess::WRITE, GraphAccess::READ_WRITE}, "write() or readWrite()");
    MLE_CHECK(image.range_.mips == 1 && image.range_.layers == 1, "pass '{}' writes '{}': name one mip and one layer of it", GraphDesc::nameOf(desc_),
              image.name_);
    return behind.image->img(image.range_.mip, image.range_.layer);
}

vk::DeviceAddress Pass::addr(const GraphBuffer& buffer) const {
    return real(buffer, {GraphAccess::READ, GraphAccess::WRITE, GraphAccess::READ_WRITE}, "read(), write() or readWrite()").buffer->address();
}

const Image& Pass::image(const GraphImage& image) const {
    return *real(image, {}, "its declaration").image;
}
const Buffer& Pass::buffer(const GraphBuffer& buffer) const {
    return *real(buffer, {}, "its declaration").buffer;
}

void Pass::dispatchIndirect(const GraphBuffer& buffer, u64 offset) {
    dispatchIndirect(real(buffer, {GraphAccess::INDIRECT}, "indirect()").buffer->vk(), offset);
}
void Pass::drawIndirect(const GraphBuffer& buffer, u64 offset, u32 draws) {
    drawIndirect(real(buffer, {GraphAccess::INDIRECT}, "indirect()").buffer->vk(), offset, draws);
}
void Pass::drawIndexedIndirect(const GraphBuffer& buffer, u64 offset, u32 draws) {
    drawIndexedIndirect(real(buffer, {GraphAccess::INDIRECT}, "indirect()").buffer->vk(), offset, draws);
}
void Pass::indices(const GraphBuffer& buffer, u64 offset, vk::IndexType type) {
    indices(real(buffer, {GraphAccess::INDEX}, "index()").buffer->vk(), offset, type);
}

Graph::Graph(GpuFrame& frame, GraphCache& cache) :
    frame_(frame),
    cache_(cache),
    number_(++graphs_) {
    MLE_CHECK(!std::exchange(cache.open_, true), "another graph still uses this cache");
    cache.graph_ = number_;
    cache.frame_ = frame.number();
}

Graph::~Graph() {
    for (const auto& pass : cache_.desc_.passes) {
        if (pass.function != nullptr) {
            pass.destroy(pass.function);
        }
    }
    cache_.functions_.clear();
    cache_.desc_.clear();
    cache_.behind_.clear();
    cache_.open_ = false;
}

template <typename Handle>
Handle Graph::add(const GraphDesc::Resource& resource, const GraphCache::Real& behind) {
    MLE_CHECK(!executed_, "'{}' comes too late, the graph runs already", resource.name);
    auto& all = cache_.behind_;
    // Somebody else may have imported the same one already.
    const auto known = std::ranges::find_if(
        all, [&](const auto& r) { return (behind.image != nullptr && r.image == behind.image) || (behind.buffer != nullptr && r.buffer == behind.buffer); });
    const auto index = as<u32>(known - all.begin());
    if (known == all.end()) {
        cache_.desc_.add(resource);
        all.push_back(behind);
    }
    MLE_CHECK(cache_.desc_.resources[index].after == resource.after, "'{}' is in this graph already, and it cannot end in two layouts", resource.name);
    return Handle{number_, index, cache_.desc_.resources[index]};
}

GraphImage Graph::image(Literal name, const GraphImageCI& ci) {
    const auto like = largeEnough(ci);
    MLE_CHECK(ci.format != Fmt::UNDEFINED && ci.layers > 0 && ci.mips > 0 && ci.mips <= mipCount(like.extent),
              "the image '{}' cannot have the format {}, {} mips and {} layers", name.text, ci.format, ci.mips, ci.layers);
    return add<GraphImage>({.name = name.text, .image = like}, {});
}

GraphBuffer Graph::buffer(Literal name, u64 size) {
    return add<GraphBuffer>({.name = name.text, .bytes = size}, {});
}

GraphImage Graph::import(Image& image, vk::ImageLayout after) {
    const GraphImageCI like{.format = image.format(), .extent = image.extent(), .mips = image.mips(), .layers = image.layers()};
    const bool filled = after == Image::UPLOADED && image.filled();
    return add<GraphImage>({.name = image.name().c_str(), .image = like, .external = true, .filled = filled, .after = after}, {.image = &image});
}

GraphBuffer Graph::import(Buffer& buffer) {
    const bool readback = buffer.data() != nullptr;
    return add<GraphBuffer>({.name = buffer.name().c_str(), .bytes = buffer.size(), .external = true, .filled = true, .readback = readback},
                            {.buffer = &buffer});
}

GraphHistory Graph::history(Literal name, const GraphHistoryCI& ci) {
    auto& all = cache_.histories_;
    auto it = std::ranges::find(all, std::string_view{name.text}, [](const auto& h) { return std::string_view{h.name.text}; });
    if (it == all.end()) {
        it = all.insert(it, {.name = name});
    }
    MLE_CHECK(std::exchange(it->graph, number_) != number_, "the history '{}' is already in this graph", name.text);
    MLE_CHECK(it->drawn == 0 || it->drawn < frame_.number(), "another graph of this frame has drawn the history '{}': each one needs a name of its own",
              name.text);
    if (const auto like = largeEnough({.format = ci.format, .extent = ci.extent, .mips = ci.mips, .layers = ci.layers}); it->like != like) {
        *it = {.name = name, .like = like, .graph = number_};
    }
    it->frame = frame_.number();

    GraphHistory ret{.prev_valid = it->drawn > 0 && it->drawn + 1 >= frame_.number()};
    if (ret.prev_valid) {
        ret.prev = add<GraphImage>({.name = name.text, .image = it->like, .external = true, .filled = true}, {.image = it->images.at(it->newest).get()});
    } else {
        ret.prev = image(name, it->like);
        clear(ret.prev, ci.clear);
    }
    ret.cur = add<GraphImage>({.name = name.text, .image = it->like, .external = true}, {.history = as<u32>(it - all.begin())});
    return ret;
}

void Graph::clear(const GraphImage& image, const vec4f& value) {
    copy("Clear").to(image).run([=](Pass& p) {
        constexpr auto LAYOUT = vk::ImageLayout::eTransferDstOptimal;
        const vk::ImageSubresourceRange all{fmtInfo(image.format()).aspect, 0, vk::RemainingMipLevels, 0, vk::RemainingArrayLayers};
        const auto clear = clearValue(image.format(), value);
        if (isDepth(image.format())) {
            p.vk().clearDepthStencilImage(p.image(image).vk(), LAYOUT, clear.depthStencil, all);
        } else {
            p.vk().clearColorImage(p.image(image).vk(), LAYOUT, clear.color, all);
        }
    });
}

PassBuilder<PassKind::GRAPHICS> Graph::graphics(Literal name, u32 number) {
    return {*this, addPass(PassKind::GRAPHICS, name, number)};
}
PassBuilder<PassKind::COMPUTE> Graph::compute(Literal name, u32 number) {
    return {*this, addPass(PassKind::COMPUTE, name, number)};
}
PassBuilder<PassKind::COPY> Graph::copy(Literal name, u32 number) {
    return {*this, addPass(PassKind::COPY, name, number)};
}

u32 Graph::addPass(PassKind kind, Literal name, u32 number) {
    MLE_CHECK(!executed_, "pass '{}' comes too late, the graph runs already", name.text);
    auto& desc = cache_.desc_;
    desc.passes.push_back({.name = name, .number = number, .kind = kind, .first_use = as<u32>(desc.uses.size())});
    return as<u32>(desc.passes.size() - 1);
}

GraphDesc::PassDesc& Graph::open(u32 pass) {
    auto& newest = cache_.desc_.passes.back();
    MLE_CHECK(&newest == &cache_.desc_.passes[pass] && newest.function == nullptr,
              "nothing can be added to a pass after run(), or when the next one has begun, here '{}'", GraphDesc::nameOf(newest));
    return newest;
}

void Graph::use(u32 pass, const GraphImage& image, GraphAccess access, const GraphLoad& load) {
    auto& pass_desc = open(pass);
    auto& desc = cache_.desc_;
    const auto name = [&] { return GraphDesc::nameOf(pass_desc); };
    MLE_CHECK(image.graph_ == number_, "pass '{}' uses the image '{}', which does not belong to this graph", name(), image.name_);
    if (isTarget(access)) {
        MLE_CHECK(image.range_.mips == 1 && image.range_.layers == 1, "pass '{}' draws into '{}': name one mip and one layer of it", name(), image.name_);
        MLE_CHECK(isDepth(image.format()) == (access != GraphAccess::COLOR), "pass '{}' cannot use '{}' like this, because its format is {}", name(),
                  image.name_, image.format());
        for (const auto& other : desc.usesOf(pass_desc)) {
            const auto& resource = desc.resources[other.resource];
            const auto extent = mipExtent(resource.image.extent, other.range.mip);
            MLE_CHECK(!isTarget(other.access) || extent == image.extent(), "pass '{}' draws into '{}' with {}x{} pixels and into '{}' with {}x{}", name(),
                      resource.name, extent.x, extent.y, image.name_, image.extent().x, image.extent().y);
        }
    }
    desc.uses.push_back({.resource = image.index_, .access = access, .range = image.range_, .load = load});
    ++pass_desc.use_count;
}

void Graph::use(u32 pass, const GraphBuffer& buffer, GraphAccess access) {
    auto& pass_desc = open(pass);
    MLE_CHECK(buffer.graph_ == number_, "pass '{}' uses the buffer '{}', which does not belong to this graph", GraphDesc::nameOf(pass_desc), buffer.name_);
    cache_.desc_.uses.push_back({.resource = buffer.index_, .access = access});
    ++pass_desc.use_count;
}

void Graph::overlap(u32 pass) {
    auto& desc = open(pass);
    const auto* before = pass > 0 ? &cache_.desc_.passes[pass - 1] : nullptr;
    const bool goes_on = before != nullptr && before->overlap != NO_INDEX && std::string_view{before->name.text} == std::string_view{desc.name.text};
    desc.overlap = goes_on ? before->overlap : pass;
}

void Graph::copy(const GraphImage& from, const GraphImage& to) {
    const auto& a = from.range_;
    const auto& b = to.range_;
    MLE_CHECK(from.format() == to.format() && from.extent() == to.extent() && a.mips == b.mips && a.layers == b.layers,
              "'{}' cannot be copied to '{}', because its format, size, mips or layers are different", from.name_, to.name_);
    copy("Copy").from(from).to(to).run([=](Pass& p) {
        for (u32 mip = 0; mip < from.range().mips; ++mip) {
            for (u32 layer = 0; layer < from.range().layers; ++layer) {
                p.copy(p.image(from), partOf(from.range(), mip, layer), p.image(to), partOf(to.range(), mip, layer));
            }
        }
    });
}

void Graph::copy(const GraphImage& from, const GraphBuffer& to) {
    const u64 bytes = imageBytes(from.format(), from.extent(), from.range_.mips, from.range_.layers);
    MLE_CHECK(bytes <= to.size(), "'{}' with {} bytes does not fit into '{}' with {}", from.name_, bytes, to.name_, to.size());
    copy("Copy").from(from).to(to).run([=](Pass& p) {
        u64 offset = 0;
        for (u32 mip = 0; mip < from.range().mips; ++mip) {
            for (u32 layer = 0; layer < from.range().layers; ++layer) {
                p.copy(p.image(from), partOf(from.range(), mip, layer), p.buffer(to).vk(), offset);
                offset += imageBytes(from.format(), from.mip(mip).extent());
            }
        }
    });
}

void Graph::show(const GraphImage& image) {
    MLE_CHECK(image.range_.mips == 1 && image.range_.layers == 1 && !isDepth(image.format()) && !fmtInfo(image.format()).integer,
              "'{}' cannot be shown: only one mip of one layer can, and only colors. Its format is {}", image.name_, image.format());
    const auto& [picture, after] = frame_.picture();
    if (picture == nullptr) {
        return;
    }
    const auto window = import(*picture, after);
    const auto shown = chosen(image, window.extent());
    const auto can = Gpu::i().card().formats.at(std::to_underlying(shown.format()));
    const bool smooth = shown.extent() != window.extent() && (can & vk::FormatFeatureFlagBits2::eSampledImageFilterLinear);
    copy("Show").from(shown).to(window).run([=](Pass& p) {
        const auto layers = [](const GraphImage& i) { return vk::ImageSubresourceLayers{vk::ImageAspectFlagBits::eColor, i.range().mip, i.range().layer, 1}; };
        const auto corner = [](const GraphImage& i) { return vk::Offset3D{as<i32>(i.extent().x), as<i32>(i.extent().y), 1}; };
        // This also makes sRGB of linear colors.
        const vk::ImageBlit2 region{
            .srcSubresource = layers(shown),
            .srcOffsets = std::array{vk::Offset3D{}, corner(shown)},
            .dstSubresource = layers(window),
            .dstOffsets = std::array{vk::Offset3D{}, corner(window)},
        };
        p.vk().blitImage2({
            .srcImage = p.image(shown).vk(),
            .srcImageLayout = vk::ImageLayout::eTransferSrcOptimal,
            .dstImage = p.image(window).vk(),
            .dstImageLayout = vk::ImageLayout::eTransferDstOptimal,
            .regionCount = 1,
            .pRegions = &region,
            .filter = smooth ? vk::Filter::eLinear : vk::Filter::eNearest,
        });
    });
}

GraphImage Graph::chosen(const GraphImage& finished, vec2u extent) {
    const auto wanted = show_setting_.get();
    if (wanted == SHOW_NOTHING) {
        cache_.not_there_.clear();
        return finished;
    }
    const auto words = split(wanted, ':');
    const auto number = [&](usize word) { return word < words.size() ? strTo<u32>(words[word]).value_or(NO_INDEX) : 0; };
    const ImageRange part{.mip = number(1), .mips = 1, .layer = number(2), .layers = 1};
    const auto& [resources, uses, passes, parts] = cache_.desc_;
    const auto has_pixels = [&](const GraphDesc::Resource& resource) {
        constexpr std::array WRITES = {GraphAccess::WRITE, GraphAccess::READ_WRITE, GraphAccess::COLOR, GraphAccess::DEPTH, GraphAccess::TO};
        const auto writes = [&](const GraphDesc::Use& use) {
            return &resources[use.resource] == &resource && std::ranges::contains(WRITES, use.access) && contains(use.range, part);
        };
        return resource.filled || std::ranges::any_of(uses, writes);
    };
    // Several can have this name, like the two images of a history. The newest one comes last.
    const auto found = std::ranges::find_last_if(resources, [&](const GraphDesc::Resource& resource) {
        const bool exists = resource.isImage() && resource.name == words.front() && part.mip < resource.image.mips && part.layer < resource.image.layers;
        return exists && words.size() <= 3 && has_pixels(resource);
    });
    if (found.empty()) {
        if (std::exchange(cache_.not_there_, wanted) != wanted) {
            std::string names;
            for (const auto& resource : resources) {
                names += resource.isImage() ? fmt::format("\n    {}, {} mips, {} layers", resource.name, resource.image.mips, resource.image.layers) : "";
            }
            MLE_W("graph.show: nothing has drawn '{}' before show(). These images are there:{}", wanted, names);
        }
        return finished;
    }
    const auto pipeline = Pipelines::i().add<ShowPC>(ComputeCI{.name = "graph.show", .shader = "mle/shaders/show.comp"});
    const auto index = as<u32>(found.begin() - resources.begin());
    const auto* imported = cache_.behind_[index].image;
    if ((imported != nullptr && !imported->ready()) || isError(pipeline.waitReady())) {
        return finished;  // It is still on its way to the card, or the log says what is wrong with the shader.
    }

    const auto from = GraphImage{number_, index, found.front()}.mip(part.mip).layer(part.layer);
    const auto to = image("graph.show", {.format = Fmt::RGBA16F, .extent = extent});
    compute("graph.show").sample(from).write(to).run([=, scale = show_scale_setting_.get()](Pass& p) {
        const vec2f size{from.extent()};
        const vec2f window{to.extent()};
        const f32 step = std::max(size.x / window.x, size.y / window.y);
        const ShowPC constants{
            .corner = (size - (window * step)) / 2.0F,
            .step = step,
            .scale = scale,
            .integers = fmtInfo(from.format()).integer ? 1U : 0U,
            .grey = vk::componentCount(fmtInfo(from.format()).vk) == 1 ? 1U : 0U,
            .src = p.tex(from),
            .dst = p.img(to),
        };
        p.dispatch(pipeline, constants, p.groups(to));
    });
    return to;
}

void Graph::execute() {
    MLE_PERF_SCOPE("Graph");
    MLE_ASSERT_THREAD(RENDER);
    MLE_CHECK(!std::exchange(executed_, true), "a graph can only run once");
    {
        MLE_PERF_SCOPE("Graph.Plan");
        cache_.plan_.build(cache_.desc_);
    }
    std::string mistakes;
    if (check_setting_.get()) {
        MLE_PERF_SCOPE("Graph.Check");
        mistakes = cache_.checker_.check(cache_.desc_, cache_.plan_);
    }
    if (dump_.exchange(false) || !mistakes.empty()) {
        MLE_I("Graph of frame {}: {}", frame_.number(), cache_.plan_.toText(cache_.desc_));
    }
    MLE_CHECK(mistakes.empty(), "the barriers of a graph are wrong, and the log has all of it:\n{}", mistakes);
    cache_.findReal();
    record();
    remember();
    cache_.dropOld();
}

void Graph::record() {
    MLE_PERF_SCOPE("Graph.Record");
    const auto& plan = cache_.plan_;
    cache_.times_.begin(frame_, plan.steps.size());
    barrier(plan.barriersAtStart());
    for (u32 step = 0; step < plan.steps.size(); ++step) {
        const auto& desc = cache_.desc_.passes[plan.steps[step]];
        std::array<char, 64> numbered{};
        if (desc.number != NO_INDEX) {
            fmt::format_to_n(numbered.data(), numbered.size() - 1, "{} {}", desc.name.text, desc.number);
        }
        Pass pass{cache_, desc, frame_.cmd()};
        pass.beginLabel(desc.number == NO_INDEX ? desc.name.text : numbered.data());
        cache_.times_.beginPass(desc);
        barrier(plan.barriersBefore(step));
        const bool draws = beginRendering(desc);
        const auto clears = [](const GraphDesc::Use& use) { return std::holds_alternative<Clear>(use.load); };
        const bool does_something = desc.function != nullptr || std::ranges::any_of(cache_.desc_.usesOf(desc), clears);
        MLE_CHECK(does_something && (draws || desc.kind != PassKind::GRAPHICS), "pass '{}' does nothing, because it has no target or no run()",
                  GraphDesc::nameOf(desc));
        if (desc.function != nullptr) {
            desc.call(desc.function, pass);
        }
        if (draws) {
            frame_.cmd().endRendering();
        }
        cache_.times_.endPass();
        pass.endLabel();
    }
    barrier(plan.barriersAtEnd());
    cache_.times_.end();
}

void Graph::barrier(std::span<const GraphPlan::Barrier> barriers) {
    if (barriers.empty()) {
        return;
    }
    auto& memory = cache_.memory_barriers_;
    auto& images = cache_.image_barriers_;
    memory.clear();
    images.clear();
    for (const auto& [slot, range, src, dst, from, to] : barriers) {
        if (slot == NO_INDEX) {
            memory.push_back({.srcStageMask = src.stages, .srcAccessMask = src.access, .dstStageMask = dst.stages, .dstAccessMask = dst.access});
            continue;
        }
        const auto& image = *cache_.real_[slot].image;
        images.push_back({
            .srcStageMask = src.stages,
            .srcAccessMask = src.access,
            .dstStageMask = dst.stages,
            .dstAccessMask = dst.access,
            .oldLayout = from,
            .newLayout = to,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image = image.vk(),
            .subresourceRange = {fmtInfo(image.format()).aspect, range.mip, range.mips, range.layer, range.layers},
        });
    }
    frame_.cmd().pipelineBarrier2({
        .memoryBarrierCount = as<u32>(memory.size()),
        .pMemoryBarriers = memory.data(),
        .imageMemoryBarrierCount = as<u32>(images.size()),
        .pImageMemoryBarriers = images.data(),
    });
}

bool Graph::beginRendering(const GraphDesc::PassDesc& pass) {
    std::array<vk::RenderingAttachmentInfo, MAX_COLORS> colors;
    vk::RenderingAttachmentInfo depth;
    u32 color_count = 0;
    vec2u extent{};
    for (u32 i = pass.first_use; i < pass.first_use + pass.use_count; ++i) {
        const auto& [resource, access, range, load] = cache_.desc_.uses[i];
        if (!isTarget(access)) {
            continue;
        }
        MLE_CHECK(access == GraphAccess::COLOR ? color_count < MAX_COLORS : !depth.imageView, "pass '{}' can have {} colors and one depth, not more",
                  GraphDesc::nameOf(pass), MAX_COLORS);
        const auto& image = *cache_.real_[cache_.plan_.slot_of[resource]].image;
        extent = image.extent(range.mip);
        auto& target = access == GraphAccess::COLOR ? colors.at(color_count++) : depth;
        target.imageView = image.view(range);
        target.imageLayout = vk::ImageLayout::eAttachmentOptimal;
        target.loadOp = std::holds_alternative<Keep>(load) ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eDontCare;
        target.storeOp = cache_.plan_.stored[i] != 0 ? vk::AttachmentStoreOp::eStore : vk::AttachmentStoreOp::eDontCare;
        if (const auto* clear = std::get_if<Clear>(&load)) {
            target.loadOp = vk::AttachmentLoadOp::eClear;
            target.clearValue = clearValue(image.format(), clear->value);
        }
        if (access == GraphAccess::DEPTH_READ) {
            target.imageLayout = vk::ImageLayout::eReadOnlyOptimal;
            target.storeOp = vk::AttachmentStoreOp::eNone;  // Any other one is a write.
        }
    }
    if (extent.x == 0) {
        return false;
    }
    const auto cmd = frame_.cmd();
    const vk::Rect2D area{.extent = {extent.x, extent.y}};
    cmd.beginRendering({
        .renderArea = area,
        .layerCount = 1,
        .colorAttachmentCount = color_count,
        .pColorAttachments = colors.data(),
        .pDepthAttachment = depth.imageView ? &depth : nullptr,
    });
    cmd.setViewport(0, vk::Viewport{.width = as<f32>(extent.x), .height = as<f32>(extent.y), .maxDepth = 1.0F});
    cmd.setScissor(0, area);
    return true;
}

void Graph::remember() {
    for (u32 i = 0; i < cache_.behind_.size(); ++i) {
        if (cache_.plan_.slot_of[i] == NO_INDEX) {
            continue;
        }
        if (const auto& [image, buffer, history] = cache_.behind_[i]; history != NO_INDEX) {
            auto& h = cache_.histories_[history];
            h.newest = 1 - h.newest;
            h.drawn = cache_.plan_.isFilled(cache_.desc_, i) ? frame_.number() : 0;
        } else if (image != nullptr) {
            image->filled_ = true;
        }
    }
}
}  // namespace mle
