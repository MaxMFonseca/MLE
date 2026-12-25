#include "Check.h"

#include <algorithm>
#include <array>
#include <variant>

#include "mle/core/Assert.h"

namespace mle {
namespace {
using Stage = vk::PipelineStageFlagBits2;
using Access = vk::AccessFlagBits2;
using Layout = vk::ImageLayout;

/// Everything that stages do with images and buffers
struct Pair {
    Stage stage{};
    Access access{};
    bool writes = false;
};
// clang-format off
constexpr std::array PAIRS = {
    Pair{Stage::eDrawIndirect, Access::eIndirectCommandRead},
    Pair{Stage::eIndexInput, Access::eIndexRead},
    Pair{Stage::eVertexShader, Access::eShaderSampledRead},
    Pair{Stage::eVertexShader, Access::eShaderStorageRead}, Pair{Stage::eVertexShader, Access::eShaderStorageWrite, true},
    Pair{Stage::eFragmentShader, Access::eShaderSampledRead},
    Pair{Stage::eFragmentShader, Access::eShaderStorageRead}, Pair{Stage::eFragmentShader, Access::eShaderStorageWrite, true},
    Pair{Stage::eComputeShader, Access::eShaderSampledRead},
    Pair{Stage::eComputeShader, Access::eShaderStorageRead}, Pair{Stage::eComputeShader, Access::eShaderStorageWrite, true},
    Pair{Stage::eEarlyFragmentTests, Access::eDepthStencilAttachmentRead}, Pair{Stage::eEarlyFragmentTests, Access::eDepthStencilAttachmentWrite, true},
    Pair{Stage::eLateFragmentTests, Access::eDepthStencilAttachmentRead}, Pair{Stage::eLateFragmentTests, Access::eDepthStencilAttachmentWrite, true},
    Pair{Stage::eColorAttachmentOutput, Access::eColorAttachmentRead}, Pair{Stage::eColorAttachmentOutput, Access::eColorAttachmentWrite, true},
    Pair{Stage::eAllTransfer, Access::eTransferRead}, Pair{Stage::eAllTransfer, Access::eTransferWrite, true},
    Pair{Stage::eHost, Access::eHostRead},
};
// clang-format on

constexpr u32 pairsOf(vk::PipelineStageFlags2 stages, vk::AccessFlags2 access = Access::eMemoryRead | Access::eMemoryWrite) {
    u32 ret = 0;
    for (u32 i = 0; i < PAIRS.size(); ++i) {
        const auto& pair = PAIRS.at(i);
        const bool in_stages = (stages & pair.stage) || ((stages & Stage::eAllCommands) && pair.stage != Stage::eHost);
        const bool in_access = (access & pair.access) || (access & (pair.writes ? Access::eMemoryWrite : Access::eMemoryRead));
        ret |= in_stages && in_access ? bit(i) : 0;
    }
    return ret;
}
constexpr u32 ALL_READS = pairsOf(Stage::eAllCommands, Access::eMemoryRead);
constexpr u32 ALL_WRITES = pairsOf(Stage::eAllCommands, Access::eMemoryWrite);

constexpr bool isIn(u32 pairs, u32 all) {
    return (pairs & ~all) == 0;
}

/// What the card does for a use
struct Work {
    u32 pairs = 0;
    Layout layout = Layout::eUndefined;  // Of an image
    ImageUseFlags use{};
};
Work workOf(GraphAccess access, PassKind kind) {
    constexpr auto DRAWING = Stage::eVertexShader | Stage::eFragmentShader;
    constexpr auto COMPUTING = Stage::eComputeShader;
    constexpr u32 SAMPLE = pairsOf(DRAWING | COMPUTING, Access::eShaderSampledRead);
    constexpr u32 LOAD = pairsOf(DRAWING | COMPUTING, Access::eShaderStorageRead);
    constexpr u32 STORE = pairsOf(DRAWING | COMPUTING, Access::eShaderStorageWrite);
    constexpr u32 TESTS = pairsOf(Stage::eEarlyFragmentTests | Stage::eLateFragmentTests);
    constexpr u32 COPY = pairsOf(Stage::eAllTransfer);
    constexpr auto TARGET = ImageUseFlagBits::TARGET;
    constexpr auto STORAGE = ImageUseFlagBits::STORAGE;
    const auto work = [access]() -> Work {
        switch (access) {
                // clang-format off
            case GraphAccess::SAMPLE:     return {SAMPLE, Layout::eReadOnlyOptimal};
            case GraphAccess::READ:       return {LOAD};
            case GraphAccess::WRITE:      return {STORE, Layout::eGeneral, STORAGE};
            case GraphAccess::READ_WRITE: return {LOAD | STORE, Layout::eGeneral, STORAGE};
            case GraphAccess::INDIRECT:   return {pairsOf(Stage::eDrawIndirect)};
            case GraphAccess::INDEX:      return {pairsOf(Stage::eIndexInput)};
            case GraphAccess::COLOR:      return {pairsOf(Stage::eColorAttachmentOutput), Layout::eAttachmentOptimal, TARGET};
            case GraphAccess::DEPTH:      return {TESTS, Layout::eAttachmentOptimal, TARGET};
            case GraphAccess::DEPTH_READ: return {(TESTS & ALL_READS) | SAMPLE, Layout::eReadOnlyOptimal, TARGET};
            case GraphAccess::FROM:       return {COPY & ALL_READS, Layout::eTransferSrcOptimal};
            case GraphAccess::TO:         return {COPY & ALL_WRITES, Layout::eTransferDstOptimal};
                // clang-format on
        }
        MLE_UNREACHABLE;
    }();
    return {work.pairs & ~(kind == PassKind::COMPUTE ? pairsOf(DRAWING) : pairsOf(COMPUTING)), work.layout, work.use};
}

/// Calls f with the place of each mip and layer in its image.
template <typename F>
void forParts(const ImageRange& range, u32 all_layers, const F& f) {
    for (u32 i = 0; i < range.mips * range.layers; ++i) {
        f(((range.mip + (i / range.layers)) * all_layers) + range.layer + (i % range.layers));
    }
}
}  // namespace

std::string GraphChecker::check(const GraphDesc& desc, const GraphPlan& plan) {
    desc_ = &desc;
    plan_ = &plan;
    mistakes_.clear();
    mistake_count_ = 0;
    begin();
    barriers(plan.barriersAtStart());
    for (u32 pass = 0; pass < desc.passes.size(); ++pass) {
        if (step_ == plan.steps.size() || plan.steps[step_] != pass) {
            leaveOut(pass);
            continue;
        }
        barriers(plan.barriersBefore(step_));
        for (const auto& u : desc.usesOf(desc.passes[pass])) {
            use(pass, u, plan.stored[as<usize>(&u - desc.uses.data())] != 0);
        }
        ++step_;
    }
    if (step_ != plan.steps.size()) {
        return "the passes run in another order than they were declared";
    }
    barriers(plan.barriersAtEnd());
    end();
    return mistakes_;
}

void GraphChecker::begin() {
    step_ = 0;
    batch_ = 0;
    missing_.assign(desc_->parts, NO_INDEX);
    parts_.assign(desc_->parts, {.wrote = ALL_WRITES, .read = ALL_READS | ALL_WRITES});  // The frame before can still do anything.
    for (u32 i = 0; i < desc_->resources.size(); ++i) {
        const auto& resource = desc_->resources[i];
        for (u32 index = 0; resource.filled && index < resource.parts(); ++index) {
            parts_[resource.first_part + index].layout = resource.isImage() ? Image::UPLOADED : Layout::eUndefined;
            parts_[resource.first_part + index].content = i;
        }
    }
}

void GraphChecker::barriers(std::span<const GraphPlan::Barrier> barriers) {
    ++batch_;
    // Those for all buffers do not help an image that has one of its own in the same batch, so they come last.
    for (const bool for_images : {true, false}) {
        for (const auto& barrier : barriers) {
            const auto& [slot, range, src, dst, from, to] = barrier;
            const Edge edge{pairsOf(src.stages), pairsOf(src.stages, src.access), pairsOf(dst.stages), pairsOf(dst.stages, dst.access)};
            if (for_images && slot != NO_INDEX) {
                forParts(range, desc_->resources[plan_->slots[slot].resource].image.layers, [&](u32 index) { changeLayout(barrier, edge, index); });
            } else if (!for_images && slot == NO_INDEX) {
                std::ranges::for_each(parts_, [&](Part& part) { part.batch != batch_ ? wait(part, edge) : void(); });
            }
        }
    }
    for (auto& part : parts_) {
        part.now = part.next;
    }
}

void GraphChecker::wait(Part& part, const Edge& edge) {
    // Either for the write itself, and it leaves the caches, or for a barrier that has done that.
    if ((part.wrote != 0 && isIn(part.wrote, edge.flushed)) || (part.now.after_write & edge.before) != 0) {
        part.next.after_write |= edge.after;
        part.next.seen_by |= edge.seen_by;
    }
    if (isIn(part.read, edge.before)) {
        part.next.after_read |= edge.after;
    }
}

void GraphChecker::changeLayout(const GraphPlan::Barrier& barrier, const Edge& edge, u32 index) {
    const u32 resource = plan_->slots[barrier.slot].resource;
    auto& part = parts_[desc_->resources[resource].first_part + index];
    if (part.batch == batch_) {
        complain(resource, index, "two barriers at once");
    }
    part.batch = batch_;
    if (barrier.from != part.layout && (barrier.from != Layout::eUndefined || barrier.to == Layout::eUndefined)) {
        complain(resource, index, fmt::format("a barrier expects {}, but it is {}", vk::to_string(barrier.from), vk::to_string(part.layout)));
    }
    if (barrier.from == barrier.to) {
        wait(part, edge);
        return;
    }
    // The change is a write, so everything before it has to be over.
    part.next = {};
    wait(part, {.before = edge.before, .flushed = edge.flushed, .after = ALL_READS});
    if (part.next.after_write == 0 || part.next.after_read == 0) {
        complain(resource, index, fmt::format("the layout changes while {} can still use it", passName(part.pass)));
    }
    part.layout = barrier.to;
    if (barrier.from == Layout::eUndefined) {
        lose(part, index);
    }
    part.wrote = 0;
    part.read = 0;
    part.next = {.seen_by = edge.seen_by, .after_write = edge.after, .after_read = edge.after};
}

void GraphChecker::lose(Part& part, u32 index) {
    if (part.content != NO_INDEX) {
        const auto& steps = plan_->steps;
        missing_[desc_->resources[part.content].first_part + index] = step_ < steps.size() ? steps[step_] : steps.back();
        part.content = NO_INDEX;
    }
}

void GraphChecker::use(u32 pass, const GraphDesc::Use& use, bool stored) {
    const auto& resource = desc_->resources[use.resource];
    const auto [pairs, layout, image_use] = workOf(use.access, desc_->passes[pass].kind);
    const u32 slot = plan_->slot_of[use.resource];
    if (slot == NO_INDEX || (resource.isImage() && !plan_->slots[slot].use.all(image_use))) {
        complain(use.resource, 0, "nothing real is there that can be used like this");
        return;
    }
    const auto& owner = desc_->resources[plan_->slots[slot].resource];
    const bool can_share = owner.image == resource.image && owner.bytes == resource.bytes && !owner.external && !resource.external;
    if (&owner != &resource && !can_share) {
        complain(use.resource, 0, fmt::format("it cannot be in the place of '{}'", owner.name));
        return;
    }
    const bool writes = (pairs & ALL_WRITES) != 0;
    const bool is_target = use.access == GraphAccess::COLOR || use.access == GraphAccess::DEPTH;
    const bool keeps = is_target ? std::holds_alternative<Keep>(use.load) : use.access != GraphAccess::WRITE && use.access != GraphAccess::TO;
    const bool can_overlap = use.access == GraphAccess::WRITE || use.access == GraphAccess::READ_WRITE;
    const u32 row = can_overlap ? desc_->passes[pass].overlap : NO_INDEX;

    forParts(use.range, resource.image.layers, [&](u32 index) {
        auto& part = parts_[owner.first_part + index];
        auto& missing = missing_[resource.first_part + index];
        if (resource.isImage() && part.layout != layout) {
            complain(use.resource, index, fmt::format("it has to be {}, but it is {}", vk::to_string(layout), vk::to_string(part.layout)));
        }
        if (part.step == step_ && (writes || part.step_wrote)) {
            complain(use.resource, index, "the pass writes it and uses it once more at the same time");
        }
        if (part.content != use.resource) {  // Another one was there.
            lose(part, index);
            part.row = NO_INDEX;
        }
        missing = is_target && !keeps ? NO_INDEX : missing;
        if (keeps && missing != NO_INDEX) {
            complain(use.resource, index, fmt::format("something that the pass needs is not there since {}", passName(missing)));
        } else if (keeps && part.content == NO_INDEX) {
            complain(use.resource, index, "the pass needs it, but nobody has written it");
        }
        if (!hasWaited(part, pairs, row)) {
            complain(use.resource, index, fmt::format("the pass does not wait for {}", passName(part.pass)));
        }
        part.content = writes ? use.resource : part.content;
        if (is_target && !stored) {
            lose(part, index);
        }
        part.pass = pass;
        part.step = step_;
        part.step_wrote = writes;
    });
}

bool GraphChecker::hasWaited(Part& part, Pairs pairs, u32 row) {
    const bool writes = (pairs & ALL_WRITES) != 0;
    const Pairs may_write = part.now.seen_by & part.now.after_read;
    const bool joins = row != NO_INDEX && part.row == row && isIn(pairs, part.before_them);
    const bool ret = joins || isIn(pairs, writes ? may_write : part.now.seen_by);
    if (writes) {
        part.wrote = (pairs & ALL_WRITES) | (joins ? part.wrote : 0);
        part.before_them = joins ? part.before_them : may_write;
        part.read = 0;
        part.now = {.after_read = ~0U};
    } else {
        // Whoever waits for this one also waits for those that it has waited for.
        part.read = pairs | (isIn(pairs, part.now.after_read) ? 0 : part.read);
        part.now.after_read = 0;
    }
    part.next = part.now;
    part.row = row;
    return ret;
}

void GraphChecker::leaveOut(u32 pass) {
    const auto& desc = desc_->passes[pass];
    if (desc.keep) {
        complain(NO_INDEX, 0, fmt::format("{} does not run, although it says keep()", passName(pass)));
    }
    for (const auto& use : desc_->usesOf(desc)) {
        const auto& resource = desc_->resources[use.resource];
        if ((workOf(use.access, desc.kind).pairs & ALL_WRITES) != 0) {
            forParts(use.range, resource.image.layers, [&](u32 index) { missing_[resource.first_part + index] = pass; });
        }
    }
}

void GraphChecker::end() {
    for (u32 i = 0; i < desc_->resources.size(); ++i) {
        const auto& resource = desc_->resources[i];
        for (u32 index = 0; resource.external && index < resource.parts(); ++index) {
            if (const u32 missing = missing_[resource.first_part + index]; missing != NO_INDEX) {
                complain(i, index, fmt::format("something that is needed after the frame is not there since {}", passName(missing)));
            }
            const auto& part = parts_[resource.first_part + index];
            if (plan_->slot_of[i] == NO_INDEX) {
                continue;
            }
            if (resource.isImage() && part.layout != resource.after) {
                complain(i, index, fmt::format("after the frame it is {}, not {}", vk::to_string(part.layout), vk::to_string(resource.after)));
            }
            if (resource.readback && part.wrote != ALL_WRITES && !isIn(pairsOf(Stage::eHost), part.now.seen_by)) {
                complain(i, index, "the CPU does not wait for it");
            }
            // The next frame begins with a barrier that waits for all writes of the card.
            if (part.wrote == 0 && (part.now.after_write & (ALL_READS | ALL_WRITES)) == 0) {
                complain(i, index, "the next frame does not wait for the change of its layout");
            }
        }
    }
}

std::string GraphChecker::passName(u32 pass) const {
    return pass == NO_INDEX ? "the frame before" : fmt::format("pass '{}'", GraphDesc::nameOf(desc_->passes[pass]));
}

void GraphChecker::complain(u32 resource, u32 index, const std::string& what) {
    constexpr u32 MAX_LINES = 10;
    if (++mistake_count_ > MAX_LINES) {
        return;
    }
    mistakes_ += step_ < plan_->steps.size() ? passName(plan_->steps[step_]) : "at the end";
    if (resource != NO_INDEX) {
        const auto& desc = desc_->resources[resource];
        const ImageRange range{.mip = index / desc.image.layers, .mips = 1, .layer = index % desc.image.layers, .layers = 1};
        mistakes_ += fmt::format(", '{}'", GraphDesc::nameOf(desc, range));
    }
    mistakes_ += fmt::format(": {}\n", what);
}
}  // namespace mle
