#include "Plan.h"

#include <algorithm>
#include <array>
#include <utility>

#include "mle/core/Assert.h"

namespace mle {
namespace {
using Stage = vk::PipelineStageFlagBits2;
using Access = vk::AccessFlagBits2;
using Layout = vk::ImageLayout;
using Scope = GraphPlan::Scope;

constexpr auto WRITES = Access::eShaderStorageWrite | Access::eColorAttachmentWrite | Access::eDepthStencilAttachmentWrite | Access::eTransferWrite;
// Other frames and uploads
constexpr Scope ALL_BEFORE{Stage::eAllCommands, Access::eMemoryWrite};
constexpr Scope ALL_AFTER{Stage::eAllCommands, Access::eMemoryRead | Access::eMemoryWrite};

/// What a use means for the card.
struct Need {
    Scope scope;
    Layout layout = Layout::eUndefined;  // Of an image
    ImageUseFlags use{};
};
Need needOf(GraphAccess access, PassKind kind) {
    constexpr auto DRAWING = Stage::eVertexShader | Stage::eFragmentShader;
    constexpr auto SHADERS = DRAWING | Stage::eComputeShader;
    constexpr auto TESTS = Stage::eEarlyFragmentTests | Stage::eLateFragmentTests;
    constexpr auto TARGET = ImageUseFlagBits::TARGET;
    constexpr auto STORAGE = ImageUseFlagBits::STORAGE;
    // In the order of GraphAccess. Blending reads the target, so COLOR does that as well.
    constexpr std::array TABLE = {
        Need{{SHADERS, Access::eShaderSampledRead}, Layout::eReadOnlyOptimal},
        Need{{SHADERS, Access::eShaderStorageRead}},
        Need{{SHADERS, Access::eShaderStorageWrite}, Layout::eGeneral, STORAGE},
        Need{{SHADERS, Access::eShaderStorageRead | Access::eShaderStorageWrite}, Layout::eGeneral, STORAGE},
        Need{{Stage::eDrawIndirect, Access::eIndirectCommandRead}},
        Need{{Stage::eIndexInput, Access::eIndexRead}},
        Need{{Stage::eColorAttachmentOutput, Access::eColorAttachmentRead | Access::eColorAttachmentWrite}, Layout::eAttachmentOptimal, TARGET},
        Need{{TESTS, Access::eDepthStencilAttachmentRead | Access::eDepthStencilAttachmentWrite}, Layout::eAttachmentOptimal, TARGET},
        Need{{TESTS | SHADERS, Access::eDepthStencilAttachmentRead | Access::eShaderSampledRead}, Layout::eReadOnlyOptimal, TARGET},
        Need{{Stage::eAllTransfer, Access::eTransferRead}, Layout::eTransferSrcOptimal},
        Need{{Stage::eAllTransfer, Access::eTransferWrite}, Layout::eTransferDstOptimal},
    };
    auto ret = TABLE.at(std::to_underlying(access));
    ret.scope.stages &= kind == PassKind::COMPUTE ? ~DRAWING : ~vk::PipelineStageFlags2{Stage::eComputeShader};
    return ret;
}

bool writes(const GraphDesc::Use& use) {
    return static_cast<bool>(needOf(use.access, PassKind::GRAPHICS).scope.access & WRITES);
}
bool isTarget(const GraphDesc::Use& use) {
    return use.access == GraphAccess::COLOR || use.access == GraphAccess::DEPTH;
}
/// Nothing of what was there before stays.
bool replaces(const GraphDesc::Use& use) {
    return isTarget(use) && !std::holds_alternative<Keep>(use.load);
}
/// It makes no sense without what was there before.
bool reads(const GraphDesc::Use& use) {
    return isTarget(use) ? !replaces(use) : use.access != GraphAccess::WRITE && use.access != GraphAccess::TO;
}

/// Calls f with the number of each part, counted from the first one of the resource.
template <typename F>
void forEachPart(const GraphDesc::Resource& resource, const ImageRange& range, const F& f) {
    for (u32 mip = range.mip; mip < range.mip + range.mips; ++mip) {
        for (u32 layer = range.layer; layer < range.layer + range.layers; ++layer) {
            f((mip * resource.image.layers) + layer);
        }
    }
}
ImageRange rangeOf(const GraphDesc::Resource& resource, u32 part) {
    return {.mip = part / resource.image.layers, .mips = 1, .layer = part % resource.image.layers, .layers = 1};
}

/// Makes a larger by b when both together are a rectangle of mips and layers.
bool joinRanges(ImageRange& a, const ImageRange& b) {
    const auto next_to = [](u32 first_a, u32 count_a, u32 first_b, u32 count_b) { return first_a + count_a == first_b || first_b + count_b == first_a; };
    if (a.mip == b.mip && a.mips == b.mips && next_to(a.layer, a.layers, b.layer, b.layers)) {
        a.layer = std::min(a.layer, b.layer);
        a.layers += b.layers;
        return true;
    }
    if (a.layer == b.layer && a.layers == b.layers && next_to(a.mip, a.mips, b.mip, b.mips)) {
        a.mip = std::min(a.mip, b.mip);
        a.mips += b.mips;
        return true;
    }
    return a == b;  // Of two buffers
}
}  // namespace

u32 GraphDesc::add(Resource resource) {
    resource.first_part = parts;
    parts += resource.parts();
    resources.push_back(resource);
    return as<u32>(resources.size() - 1);
}

void GraphDesc::clear() {
    resources.clear();
    uses.clear();
    passes.clear();
    parts = 0;
}

std::string GraphDesc::nameOf(const PassDesc& pass) {
    return pass.number == NO_INDEX ? pass.name.text : fmt::format("{} {}", pass.name.text, pass.number);
}

std::string GraphDesc::nameOf(const Resource& resource, const ImageRange& range) {
    std::string ret = resource.name;
    const auto add = [&ret](const char* what, u32 first, u32 count, u32 all) {
        if (count < all) {
            ret += count == 1 ? fmt::format(" {} {}", what, first) : fmt::format(" {}s {} to {}", what, first, first + count - 1);
        }
    };
    add("mip", range.mip, range.mips, resource.image.mips);
    add("layer", range.layer, range.layers, resource.image.layers);
    return ret;
}

void GraphPlan::build(const GraphDesc& desc) {
    leaveOut(desc);
    share(desc);
    synchronize(desc);
    join();
}

void GraphPlan::leaveOut(const GraphDesc& desc) {
    needed_.clear();
    for (const auto& resource : desc.resources) {
        needed_.resize(resource.first_part + resource.parts(), resource.external ? 1 : 0);
    }
    steps.clear();
    stored.assign(desc.uses.size(), 0);
    for (u32 pass = as<u32>(desc.passes.size()); pass-- > 0;) {
        const auto uses = desc.usesOf(desc.passes[pass]);
        bool runs = desc.passes[pass].keep;
        for (const auto& use : uses) {
            const auto& resource = desc.resources[use.resource];
            u8 needed = 0;
            forEachPart(resource, use.range, [&](u32 part) { needed |= needed_[resource.first_part + part]; });
            stored[as<usize>(&use - desc.uses.data())] = needed;
            runs |= needed != 0 && writes(use);
        }
        if (!runs) {
            continue;
        }
        steps.push_back(pass);
        for (const auto& use : uses) {
            // Somebody has to write what it reads. Nobody has to write what it replaces.
            if (const auto& resource = desc.resources[use.resource]; reads(use) || replaces(use)) {
                forEachPart(resource, use.range, [&](u32 part) { needed_[resource.first_part + part] = reads(use) ? 1 : 0; });
            }
        }
    }
    std::ranges::reverse(steps);
}

void GraphPlan::share(const GraphDesc& desc) {
    lives_.assign(desc.resources.size(), {});
    for (u32 step = 0; step < steps.size(); ++step) {
        const auto& pass = desc.passes[steps[step]];
        for (const auto& use : desc.usesOf(pass)) {
            auto& life = lives_[use.resource];
            life.first = std::min(life.first, step);
            life.last = step;
            life.use |= desc.resources[use.resource].isImage() ? needOf(use.access, pass.kind).use : ImageUseFlags{};
        }
    }

    slots.clear();
    slot_of.assign(desc.resources.size(), NO_INDEX);
    for (const u32 pass : steps) {
        for (const auto& [index, access, range, load] : desc.usesOf(desc.passes[pass])) {
            if (slot_of[index] != NO_INDEX) {
                continue;
            }
            const auto& resource = desc.resources[index];
            const auto& life = lives_[index];
            const auto fits = [&](const Slot& slot) {
                const auto& other = desc.resources[slot.resource];
                return slot.last_step < life.first && slot.use == life.use && other.image == resource.image && other.bytes == resource.bytes && !other.external;
            };
            auto slot = resource.external ? slots.end() : std::ranges::find_if(slots, fits);
            if (slot == slots.end()) {
                slot = slots.insert(slot, {.resource = index, .use = life.use});
            }
            slot->last_step = life.last;
            slot_of[index] = as<u32>(slot - slots.begin());
        }
    }
}

void GraphPlan::synchronize(const GraphDesc& desc) {
    changes_.clear();
    parts_.assign(desc.parts, {});
    for (u32 i = 0; i < desc.resources.size(); ++i) {
        if (const auto& resource = desc.resources[i]; resource.filled) {
            const Part before{.resource = i, .filled = true, .layout = resource.isImage() ? Image::UPLOADED : Layout::eUndefined};
            std::ranges::fill(std::span{parts_}.subspan(resource.first_part, resource.parts()), before);
        }
    }
    for (u32 step = 0; step < steps.size(); ++step) {
        for (const auto& use : desc.usesOf(desc.passes[steps[step]])) {
            change(desc, step, use);
        }
    }
    changeBack(desc);
}

void GraphPlan::change(const GraphDesc& desc, u32 step, const GraphDesc::Use& use) {
    const auto& pass = desc.passes[steps[step]];
    const auto& resource = desc.resources[use.resource];
    const u32 slot = slot_of[use.resource];
    const auto need = needOf(use.access, pass.kind);
    const auto layout = resource.isImage() ? need.layout : Layout::eUndefined;
    const u32 overlap = use.access == GraphAccess::WRITE || use.access == GraphAccess::READ_WRITE ? pass.overlap : NO_INDEX;

    forEachPart(resource, use.range, [&](u32 index) {
        auto& part = parts_[desc.resources[slots[slot].resource].first_part + index];
        if (part.resource != use.resource) {  // It has nothing yet, or what another one has left there.
            part.resource = use.resource;
            part.filled = false;
            part.layout = Layout::eUndefined;
            part.overlap = NO_INDEX;
        }
        const auto name = [&] { return GraphDesc::nameOf(resource, rangeOf(resource, index)); };
        MLE_CHECK(part.filled || !reads(use), "pass '{}' needs what is in '{}', but nobody has written it before", GraphDesc::nameOf(pass), name());
        MLE_CHECK(part.step != step || (!writes(use) && !part.wrote), "pass '{}' writes '{}' and uses it once more at the same time", GraphDesc::nameOf(pass),
                  name());

        const bool first = !part.scope.stages;
        const bool only_reads = !writes(use) && !(part.scope.access & WRITES);
        const bool overlaps = overlap != NO_INDEX && part.overlap == overlap;
        if (part.layout != layout || (!first && !only_reads && !overlaps)) {
            part.change = as<u32>(changes_.size());
            changes_.push_back({.batch = first ? 0 : step + 1});
            auto& barrier = changes_.back().barrier;
            barrier.slot = resource.isImage() ? slot : NO_INDEX;
            barrier.range = resource.isImage() ? rangeOf(resource, index) : ImageRange{};
            barrier.src = first ? ALL_BEFORE : Scope{part.scope.stages, part.scope.access & WRITES};
            barrier.from = std::exchange(part.layout, layout);
            barrier.to = layout;
            part.scope = {};
        }
        part.scope.stages |= need.scope.stages;
        part.scope.access |= need.scope.access;
        if (part.change != NO_INDEX) {
            changes_[part.change].barrier.dst = part.scope;  // It is for everybody until the next change.
        }
        part.step = step;
        part.wrote = writes(use);
        part.overlap = overlap;
        part.filled |= writes(use);
    });
}

void GraphPlan::changeBack(const GraphDesc& desc) {
    const u32 end = as<u32>(steps.size()) + 1;
    for (u32 slot = 0; slot < slots.size(); ++slot) {
        const auto& resource = desc.resources[slots[slot].resource];
        for (u32 i = 0; resource.external && i < resource.parts(); ++i) {
            const auto& part = parts_[resource.first_part + i];
            const Scope src = part.scope.stages ? Scope{part.scope.stages, part.scope.access & WRITES} : ALL_BEFORE;
            if (resource.isImage() && part.layout != resource.after) {
                changes_.push_back({end, {slot, rangeOf(resource, i), src, ALL_AFTER, part.layout, resource.after}});
            } else if (resource.readback && ((part.scope.access & WRITES) || part.change != NO_INDEX)) {  // Without a write there are no changes.
                changes_.push_back({end, {.src = src, .dst = {Stage::eHost, Access::eHostRead}}});
            }
        }
    }
}

void GraphPlan::join() {
    barriers_.assign(1, {.src = ALL_BEFORE, .dst = ALL_AFTER});
    batches_.assign(1, 0);
    for (const auto& change : changes_) {
        if (change.batch == 0) {
            add(change.barrier);
        }
    }
    auto change = changes_.cbegin();
    for (u32 batch = 1; batch < steps.size() + 2; ++batch) {
        batches_.push_back(as<u32>(barriers_.size()));
        for (; change != changes_.cend() && change->batch <= batch; ++change) {
            if (change->batch == batch) {
                add(change->barrier);
            }
        }
    }
    batches_.push_back(as<u32>(barriers_.size()));
}

void GraphPlan::add(Barrier barrier) {
    for (usize i = barriers_.size(); i-- > batches_.back();) {
        const auto& other = barriers_[i];
        const bool same = other.slot == barrier.slot && other.src == barrier.src && other.dst == barrier.dst && other.from == barrier.from;
        if (same && other.to == barrier.to && joinRanges(barrier.range, other.range)) {
            barriers_.erase(barriers_.begin() + as<isize>(i));
        }
    }
    barriers_.push_back(barrier);
}

bool GraphPlan::isFilled(const GraphDesc& desc, u32 resource) const {
    const auto& like = desc.resources[resource];
    return slot_of[resource] != NO_INDEX && std::ranges::all_of(std::span{parts_}.subspan(like.first_part, like.parts()), &Part::filled);
}

std::string GraphPlan::toText(const GraphDesc& desc) const {
    std::string text = fmt::format("{} of {} passes run\n\n", steps.size(), desc.passes.size());
    const auto pass_name = [&](u32 step) { return GraphDesc::nameOf(desc.passes[steps[step]]); };
    for (u32 i = 0; i < desc.resources.size(); ++i) {
        const auto& resource = desc.resources[i];
        const auto& [format, extent, mips, layers] = resource.image;
        text += fmt::format("{:<24} ", resource.name);
        text += resource.isImage() ? fmt::format("{} {}x{}, {} mips, {} layers, ", format, extent.x, extent.y, mips, layers) : "";
        text += bytesToString(resource.isImage() ? imageBytes(format, extent, mips, layers) : resource.bytes);
        if (slot_of[i] == NO_INDEX) {
            text += ", not used\n";
            continue;
        }
        const u32 owner = slots[slot_of[i]].resource;
        text += fmt::format(", from {} to {}{}{}\n", pass_name(lives_[i].first), pass_name(lives_[i].last), resource.external ? ", stays" : "",
                            owner != i ? fmt::format(", in the place of {}", desc.resources[owner].name) : "");
    }

    const auto add_barriers = [&](const std::string& title, std::span<const Barrier> barriers) {
        text += "\n" + title + "\n";
        for (const auto& [slot, range, src, dst, from, to] : barriers) {
            const auto name = slot == NO_INDEX ? "buffers" : GraphDesc::nameOf(desc.resources[slots[slot].resource], range);
            text += fmt::format("    barrier for {}, {} to {}: {} {} -> {} {}\n", name, vk::to_string(from), vk::to_string(to), vk::to_string(src.stages),
                                vk::to_string(src.access), vk::to_string(dst.stages), vk::to_string(dst.access));
        }
    };
    add_barriers("At the start", barriersAtStart());
    for (u32 pass = 0, step = 0; pass < desc.passes.size(); ++pass) {
        const auto& pass_desc = desc.passes[pass];
        if (step == steps.size() || steps[step] != pass) {
            text += "\n" + GraphDesc::nameOf(pass_desc) + ", does not run\n";
            continue;
        }
        add_barriers(GraphDesc::nameOf(pass_desc), barriersBefore(step++));
        for (const auto& use : desc.usesOf(pass_desc)) {
            text += fmt::format("    {} {}", toLower(enumName(use.access)), GraphDesc::nameOf(desc.resources[use.resource], use.range));
            if (isTarget(use)) {
                text += std::array{", discard", ", keep", ", clear"}.at(use.load.index());
                text += stored[as<usize>(&use - desc.uses.data())] != 0 ? ", store" : "";
            }
            text += '\n';
        }
    }
    add_barriers("At the end", barriersAtEnd());
    return text;
}
}  // namespace mle
