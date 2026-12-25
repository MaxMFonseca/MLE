#include "GraphTest.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <optional>
#include <span>
#include <utility>
#include <variant>

namespace {
using Stages = vk::PipelineStageFlags2;
using Stage = vk::PipelineStageFlagBits2;
using Accesses = vk::AccessFlags2;
using Access = vk::AccessFlagBits2;
using Layout = vk::ImageLayout;

/// What one stage does
struct Act {
    Stage stage;
    Access access;
};
constexpr std::array WRITING = {Access::eShaderStorageWrite, Access::eColorAttachmentWrite, Access::eDepthStencilAttachmentWrite, Access::eTransferWrite};
bool writesWith(Access access) {
    return std::ranges::contains(WRITING, access);
}
std::vector<Act> actsOf(GraphAccess access, PassKind kind) {
    const auto in_shaders = [&](std::initializer_list<Access> accesses) {
        std::vector<Act> ret;
        for (const auto a : accesses) {
            if (kind == PassKind::COMPUTE) {
                ret.push_back({Stage::eComputeShader, a});
            } else {
                ret.push_back({Stage::eVertexShader, a});
                ret.push_back({Stage::eFragmentShader, a});
            }
        }
        return ret;
    };
    constexpr auto DEPTH_IN = Access::eDepthStencilAttachmentRead;
    constexpr auto DEPTH_OUT = Access::eDepthStencilAttachmentWrite;
    switch (access) {
        case GraphAccess::SAMPLE:
            return in_shaders({Access::eShaderSampledRead});
        case GraphAccess::READ:
            return in_shaders({Access::eShaderStorageRead});
        case GraphAccess::WRITE:
            return in_shaders({Access::eShaderStorageWrite});
        case GraphAccess::READ_WRITE:
            return in_shaders({Access::eShaderStorageRead, Access::eShaderStorageWrite});
        case GraphAccess::INDIRECT:
            return {{Stage::eDrawIndirect, Access::eIndirectCommandRead}};
        case GraphAccess::INDEX:
            return {{Stage::eIndexInput, Access::eIndexRead}};
        case GraphAccess::COLOR:
            return {{Stage::eColorAttachmentOutput, Access::eColorAttachmentRead}, {Stage::eColorAttachmentOutput, Access::eColorAttachmentWrite}};
        case GraphAccess::DEPTH:
            return {{Stage::eEarlyFragmentTests, DEPTH_IN},
                    {Stage::eEarlyFragmentTests, DEPTH_OUT},
                    {Stage::eLateFragmentTests, DEPTH_IN},
                    {Stage::eLateFragmentTests, DEPTH_OUT}};
        case GraphAccess::DEPTH_READ: {
            auto ret = in_shaders({Access::eShaderSampledRead});
            ret.push_back({Stage::eEarlyFragmentTests, DEPTH_IN});
            ret.push_back({Stage::eLateFragmentTests, DEPTH_IN});
            return ret;
        }
        case GraphAccess::FROM:
            return {{Stage::eAllTransfer, Access::eTransferRead}};
        case GraphAccess::TO:
            return {{Stage::eAllTransfer, Access::eTransferWrite}};
    }
    return {};
}
Layout layoutOf(GraphAccess access) {
    switch (access) {
        case GraphAccess::SAMPLE:
        case GraphAccess::DEPTH_READ:
            return Layout::eReadOnlyOptimal;
        case GraphAccess::WRITE:
        case GraphAccess::READ_WRITE:
            return Layout::eGeneral;
        case GraphAccess::COLOR:
        case GraphAccess::DEPTH:
            return Layout::eAttachmentOptimal;
        case GraphAccess::FROM:
            return Layout::eTransferSrcOptimal;
        case GraphAccess::TO:
            return Layout::eTransferDstOptimal;
        default:
            return Layout::eUndefined;
    }
}

bool hasStage(Stages stages, Stage stage) {
    return (stages & stage) || ((stages & Stage::eAllCommands) && stage != Stage::eHost);
}
bool has(const GraphPlan::Scope& scope, const Act& act) {
    const auto any = writesWith(act.access) ? Access::eMemoryWrite : Access::eMemoryRead;
    return hasStage(scope.stages, act.stage) && ((scope.access & act.access) || (scope.access & any));
}

constexpr std::array ALL_STAGES = {Stage::eDrawIndirect,       Stage::eIndexInput,        Stage::eVertexShader,  Stage::eFragmentShader,
                                   Stage::eEarlyFragmentTests, Stage::eLateFragmentTests, Stage::eComputeShader, Stage::eColorAttachmentOutput,
                                   Stage::eAllTransfer};

/// Something that happens to a part: a use, or a barrier
struct Event {
    std::vector<Act> acts{};
    const GraphPlan::Barrier* barrier = nullptr;
    u32 batch = 0;                                  // Barriers with the same one happen at once.
    std::optional<std::pair<u32, u32>> overlaps{};  // A row of passes and what they write: all with the same ones may do it at the same time.
    std::string who = "another frame";
    bool cpu = false;  // It reads when it wants, and nobody waits for that.

    [[nodiscard]] bool changesLayout() const { return barrier != nullptr && barrier->from != barrier->to; }
    [[nodiscard]] bool writes() const {
        return changesLayout() || std::ranges::any_of(acts, [](const Act& act) { return writesWith(act.access); });
    }
};
using Events = std::vector<Event>;

/// Whether `to` waits for one act of an earlier event, and sees it when it is a write. Without `act`, the earlier event changes the layout.
bool waits(const Events& events, usize first, const Act* act, usize last, const Act* to) {
    Stages after;  // Everything in these stages comes later.
    bool available = act == nullptr;
    bool seen = false;
    if (act == nullptr) {
        after = events[first].barrier->dst.stages;
        seen = to != nullptr && has(events[first].barrier->dst, *to);
    }
    const auto covers = [&](const GraphPlan::Scope& src) {
        return (act != nullptr && hasStage(src.stages, act->stage)) ||
               std::ranges::any_of(ALL_STAGES, [&](Stage stage) { return hasStage(after, stage) && hasStage(src.stages, stage); });
    };
    const bool is_write = act == nullptr || writesWith(act->access);
    const auto done = [&] { return to != nullptr && (is_write ? seen : hasStage(after, to->stage)); };
    // What is in the same batch happens at the same time.
    for (usize i = first + 1; !done() && events[i].batch != events[last].batch;) {
        Stages new_after = after;
        bool new_available = available;
        const u32 batch = events[i].batch;
        for (; events[i].batch == batch; ++i) {
            const auto* barrier = events[i].barrier;
            if (barrier == nullptr || batch == events[first].batch || !covers(barrier->src)) {
                continue;
            }
            new_after |= barrier->dst.stages;
            const bool flushes = act != nullptr && has(barrier->src, *act);
            const bool chained = available && std::ranges::any_of(ALL_STAGES, [&](Stage s) { return hasStage(after, s) && hasStage(barrier->src.stages, s); });
            new_available |= flushes || chained;
            seen |= to != nullptr && (flushes || chained) && has(barrier->dst, *to);
        }
        after = new_after;
        available = new_available;
    }
    if (to == nullptr) {  // A change of the layout waits by itself.
        const auto& src = events[last].barrier->src;
        const bool chained = available && std::ranges::any_of(ALL_STAGES, [&](Stage s) { return hasStage(after, s) && hasStage(src.stages, s); });
        return is_write ? chained || (act != nullptr && has(src, *act)) : covers(src);
    }
    return done();
}

bool isOrdered(const Events& events, usize first, usize last) {
    const auto& a = events[first];
    const auto& b = events[last];
    if (!a.writes() && !b.writes()) {
        return true;
    }
    const auto ends = [&](const Act* act) {
        return b.changesLayout() ? waits(events, first, act, last, nullptr)
                                 : std::ranges::all_of(b.acts, [&](const Act& to) { return waits(events, first, act, last, &to); });
    };
    return a.changesLayout() ? ends(nullptr) : std::ranges::all_of(a.acts, [&](const Act& act) { return ends(&act); });
}

bool writes(GraphAccess access, PassKind kind) {
    return std::ranges::any_of(actsOf(access, kind), [](const Act& act) { return writesWith(act.access); });
}

/// Whose pixels are somewhere, and which pass has made them
struct Paint {
    u32 resource = 0;
    u32 pass = 0;
    bool operator==(const Paint&) const = default;
};
constexpr u32 BEFORE = NO_INDEX;  // They come from before the frame.

bool replaces(const GraphDesc::Use& use) {
    return (use.access == GraphAccess::COLOR || use.access == GraphAccess::DEPTH) && !std::holds_alternative<Keep>(use.load);
}
void paint(std::vector<Paint>& there, const GraphDesc::Use& use, PassKind kind, u32 pass) {
    if (writes(use.access, kind)) {
        std::erase_if(there, [&](const Paint& other) { return replaces(use) || other.resource != use.resource; });
        there.push_back({use.resource, pass});
    }
}
bool contains(const ImageRange& r, u32 mip, u32 layer) {
    return mip >= r.mip && mip < r.mip + r.mips && layer >= r.layer && layer < r.layer + r.layers;
}
/// Everything that can happen in another frame
Event anything(u32 batch) {
    Event ret{.batch = batch};
    for (const auto stage : ALL_STAGES) {
        ret.acts.push_back({stage, Access::eShaderSampledRead});
        ret.acts.push_back({stage, Access::eTransferWrite});
    }
    return ret;
}

/// What happens to one mip of one layer of a real image, or to a real buffer
class Story final {
  public:
    MLE_NO_COPY_MOVE(Story)
    Story(const GraphDesc& desc, const GraphPlan& plan, u32 slot, u32 part) :
        desc_(desc),
        plan_(plan),
        slot_(slot),
        owner_(desc.resources[plan.slots[slot].resource]),
        mip_(part / owner_.image.layers),
        layer_(part % owner_.image.layers),
        layout_(owner_.filled && owner_.isImage() ? Image::UPLOADED : Layout::eUndefined),
        there_(paintsBefore(0, plan.slots[slot].resource)) {}
    ~Story() = default;

    [[nodiscard]] bool has(const GraphPlan::Barrier& barrier) const { return barrier.slot == slot_ && contains(barrier.range, mip_, layer_); }

    /// The first thing that is wrong, or nothing
    std::string judge() {
        add(plan_.barriersAtStart());
        for (u32 step = 0; step < plan_.steps.size(); ++step) {
            add(plan_.barriersBefore(step));
            add(plan_.steps[step]);
        }
        add(plan_.barriersAtEnd());
        if (owner_.external) {
            addNextFrame();
        }
        for (usize last = 1; last < events_.size() && wrong_.empty(); ++last) {
            judgeOrder(last);
        }
        return wrong_;
    }

  private:
    void expect(bool right, const std::string& what) {
        if (!right && wrong_.empty()) {
            wrong_ = fmt::format("{} mip {} layer {}: {}", owner_.name, mip_, layer_, what);
        }
    }

    void add(std::span<const GraphPlan::Barrier> barriers) {
        ++batch_;
        const auto before = layout_;
        for (const auto& barrier : barriers) {
            if (has(barrier) || barrier.slot == NO_INDEX) {
                events_.push_back({.barrier = &barrier, .batch = batch_, .who = fmt::format("barrier in batch {}", batch_)});
            }
            if (has(barrier)) {
                const bool empties = barrier.from == Layout::eUndefined;
                expect(empties ? barrier.to != Layout::eUndefined : barrier.from == before, fmt::format("old layout in batch {}", batch_));
                layout_ = barrier.to;
                there_ = empties ? std::vector<Paint>{} : there_;
            }
        }
    }

    void add(u32 pass) {
        ++batch_;
        const auto& desc = desc_.passes[pass];
        for (u32 i = desc.first_use; i < desc.first_use + desc.use_count; ++i) {
            if (const auto& use = desc_.uses[i]; plan_.slot_of[use.resource] == slot_ && contains(use.range, mip_, layer_)) {
                add(pass, use, plan_.stored[i] != 0);
            }
        }
    }

    void add(u32 pass, const GraphDesc::Use& use, bool stored) {
        const auto& desc = desc_.passes[pass];
        const auto who = GraphDesc::nameOf(desc);
        const bool storage = use.access == GraphAccess::WRITE || use.access == GraphAccess::READ_WRITE;
        const bool target = use.access == GraphAccess::COLOR || use.access == GraphAccess::DEPTH;
        const bool needs_old = !replaces(use) && use.access != GraphAccess::WRITE && use.access != GraphAccess::TO;
        expect(!owner_.isImage() || layout_ == layoutOf(use.access), "layout in " + who);
        expect(!needs_old || there_ == paintsBefore(pass, use.resource), "pixels for " + who);
        events_.push_back({
            .acts = actsOf(use.access, desc.kind),
            .batch = batch_,
            .overlaps = desc.overlap != NO_INDEX && storage ? std::optional{std::pair{desc.overlap, use.resource}} : std::nullopt,
            .who = who,
        });
        paint(there_, use, desc.kind, pass);
        if (target && !stored) {
            there_.clear();
        }
    }

    void addNextFrame() {
        // It begins with a barrier for everything.
        static constexpr GraphPlan::Barrier ALL{.src = {Stage::eAllCommands, Access::eMemoryWrite},
                                                .dst = {Stage::eAllCommands, Access::eMemoryRead | Access::eMemoryWrite}};
        expect(!owner_.isImage() || layout_ == owner_.after, "layout after the frame");
        expect(there_ == paintsBefore(as<u32>(desc_.passes.size()), plan_.slots[slot_].resource), "pixels after the frame");
        if (owner_.readback && std::ranges::any_of(there_, [](const Paint& p) { return p.pass != BEFORE; })) {
            events_.push_back({.acts = {{Stage::eHost, Access::eHostRead}}, .batch = ++batch_, .who = "the CPU", .cpu = true});
        }
        events_.push_back({.barrier = &ALL, .batch = ++batch_});
        events_.push_back(anything(++batch_));
    }

    /// What this part has to have before a pass, when every pass runs
    [[nodiscard]] std::vector<Paint> paintsBefore(u32 pass, u32 resource) const {
        std::vector<Paint> ret;
        if (desc_.resources[resource].filled) {
            ret.push_back({resource, BEFORE});
        }
        for (u32 i = 0; i < pass; ++i) {
            for (const auto& use : desc_.usesOf(desc_.passes[i])) {
                if (use.resource == resource && contains(use.range, mip_, layer_)) {
                    paint(ret, use, desc_.passes[i].kind, i);
                }
            }
        }
        return ret;
    }

    /// An event has to wait for each one before it, all the way back.
    void judgeOrder(usize last) {
        const auto is_only_barrier = [](const Event& event) { return event.acts.empty() && !event.changesLayout(); };
        if (is_only_barrier(events_[last])) {
            return;
        }
        bool overlaps = events_[last].overlaps.has_value();
        for (usize first = last; first-- > 0;) {
            if (is_only_barrier(events_[first]) || events_[first].cpu) {
                continue;
            }
            overlaps &= events_[first].overlaps == events_[last].overlaps;
            expect(overlaps || isOrdered(events_, first, last), fmt::format("{} does not wait for {}", events_[last].who, events_[first].who));
        }
    }

    const GraphDesc& desc_;
    const GraphPlan& plan_;
    u32 slot_;
    const GraphDesc::Resource& owner_;
    u32 mip_;
    u32 layer_;

    Events events_{anything(0)};
    u32 batch_ = 0;
    Layout layout_;
    std::vector<Paint> there_;
    std::string wrong_;
};
}  // namespace

std::string judge(const GraphDesc& desc, const GraphPlan& plan, const GraphPlan::Barrier* changed) {
    for (u32 i = 0; i < desc.passes.size(); ++i) {
        if (desc.passes[i].keep && !std::ranges::contains(plan.steps, i)) {
            return GraphDesc::nameOf(desc.passes[i]) + " does not run";
        }
    }
    for (const auto& use : desc.uses) {
        if (desc.resources[use.resource].external && plan.slot_of[use.resource] == NO_INDEX && writes(use.access, {})) {
            return fmt::format("nobody writes {}", desc.resources[use.resource].name);
        }
    }
    for (u32 slot = 0; slot < plan.slots.size(); ++slot) {
        for (u32 part = 0; part < desc.resources[plan.slots[slot].resource].parts(); ++part) {
            Story story{desc, plan, slot, part};
            if (changed != nullptr && changed->slot != NO_INDEX && !story.has(*changed)) {
                continue;
            }
            if (auto wrong = story.judge(); !wrong.empty()) {
                return wrong;
            }
        }
    }
    return {};
}

RandomGraph::RandomGraph(u64 seed) :
    rng_(seed) {
}

void RandomGraph::makeThings(Graph& g) {
    constexpr std::array FORMATS = {Fmt::RGBA8, Fmt::RGBA8, Fmt::D32F};
    for (u64 count = rng_.rngu(1, 7); count > 0; --count) {
        const bool stays = rng_.maybe(0.3F);
        const bool filled = rng_.maybe();
        Thing thing{.is_image = rng_.maybe(0.75F)};
        if (thing.is_image) {
            const GraphImageCI ci{
                .format = FORMATS.at(rng_.rngu(0, FORMATS.size() - 1)),
                .extent = {16, 16},
                .mips = as<u32>(rng_.rngu(1, 3)),
                .layers = as<u32>(rng_.rngu(1, 3)),
            };
            if (stays) {
                images_.push_back(fakeImage(fmt::format("Import{}", images_.size()), ci, filled));
            }
            thing.image = stays ? g.import(*images_.back()) : g.image("Image", ci);
            thing.written.resize(usize{ci.mips} * ci.layers, stays && filled);
        } else {
            if (stays) {
                buffers_.push_back(fakeBuffer(fmt::format("Buffer{}", buffers_.size()), rng_.maybe()));
            }
            thing.buffer = stays ? g.import(*buffers_.back()) : g.buffer("Buffer", 256);
            thing.written.resize(1, stays);
        }
        things_.push_back(std::move(thing));
    }
}

RandomGraph::Use RandomGraph::randomUse(PassKind kind, u32 target_mip) {
    Use use{.thing = rng_.rngu(0, things_.size() - 1), .range = {.mips = 1, .layers = 1}};
    const auto& thing = things_[use.thing];
    const auto all = thing.is_image ? thing.image.range() : use.range;
    use.target = kind == PassKind::GRAPHICS && thing.is_image && rng_.maybe(0.6F);
    use.range.mip = use.target ? target_mip : as<u32>(rng_.rngu(0, all.mips - 1));
    use.range.layer = as<u32>(rng_.rngu(0, all.layers - 1));
    if (!use.target) {
        use.range.mips = as<u32>(rng_.rngu(1, all.mips - use.range.mip));
        use.range.layers = as<u32>(rng_.rngu(1, all.layers - use.range.layer));
    }
    use.readable = true;
    for (u32 i = 0; i < thing.written.size(); ++i) {
        use.readable &= !contains(use.range, i / all.layers, i % all.layers) || thing.written[i];
    }
    const bool can_write = use.target || kind != PassKind::GRAPHICS;
    use.writes = can_write && (!use.readable || (use.target && !isDepth(use)) || rng_.maybe());
    return use;
}

bool RandomGraph::isPossible(const Use& use) const {
    return (use.readable || use.writes) && (!use.target || use.range.mip < things_[use.thing].image.range().mips);
}

bool RandomGraph::isDepth(const Use& use) const {
    return things_[use.thing].is_image && things_[use.thing].image.format() == Fmt::D32F;
}

bool RandomGraph::areInTheWay(const Use& a, const Use& b) const {
    const auto meet = [](u32 first_a, u32 count_a, u32 first_b, u32 count_b) { return first_a < first_b + count_b && first_b < first_a + count_a; };
    const bool same_part =
        a.thing == b.thing && meet(a.range.mip, a.range.mips, b.range.mip, b.range.mips) && meet(a.range.layer, a.range.layers, b.range.layer, b.range.layers);
    const bool two_depths = a.target && b.target && isDepth(a) && isDepth(b);
    return two_depths || (same_part && (a.writes || b.writes));
}

void RandomGraph::add(PassBuilder<PassKind::GRAPHICS>& pass, const Use& use) {
    const auto& thing = things_[use.thing];
    if (!use.target) {
        !thing.is_image&& rng_.maybe(0.3F) ? void(pass.index(thing.buffer)) : addReader(pass, use);
        return;
    }
    const auto image = thing.image.mip(use.range.mip).layer(use.range.layer);
    const std::array loads = {GraphLoad{Clear{}}, GraphLoad{Discard{}}, GraphLoad{Keep{}}};
    const auto& load = loads.at(rng_.rngu(0, use.readable ? 2 : 1));
    if (!isDepth(use)) {
        pass.color(image, load);
    } else if (use.writes) {
        pass.depth(image, load);
    } else {
        pass.depthRead(image);
    }
}

void RandomGraph::add(PassBuilder<PassKind::COMPUTE>& pass, const Use& use) {
    if (!use.writes) {
        addReader(pass, use);
        return;
    }
    const auto write = [&](const auto& handle) { use.readable&& rng_.maybe() ? pass.readWrite(handle) : pass.write(handle); };
    const auto& thing = things_[use.thing];
    thing.is_image ? write(partOf(use)) : write(thing.buffer);
}

void RandomGraph::add(PassBuilder<PassKind::COPY>& pass, const Use& use) {
    const auto copy = [&](const auto& handle) { use.writes ? pass.to(handle) : pass.from(handle); };
    const auto& thing = things_[use.thing];
    thing.is_image ? copy(partOf(use)) : copy(thing.buffer);
}

template <typename Builder>
void RandomGraph::addReader(Builder& pass, const Use& use) {
    if (const auto& thing = things_[use.thing]; thing.is_image) {
        pass.sample(partOf(use));
    } else {
        rng_.maybe(0.3F) ? pass.indirect(thing.buffer) : pass.read(thing.buffer);
    }
}

GraphImage RandomGraph::partOf(const Use& use) const {
    return things_[use.thing].image.mips(use.range.mip, use.range.mips).layers(use.range.layer, use.range.layers);
}

template <PassKind KIND>
void RandomGraph::fill(PassBuilder<KIND> pass) {
    std::vector<Use> uses;
    const u32 target_mip = as<u32>(rng_.rngu(0, 2));  // All targets have the same size.
    for (u64 tries = rng_.rngu(1, 5); tries > 0; --tries) {
        const auto use = randomUse(KIND, target_mip);
        if (!isPossible(use) || std::ranges::any_of(uses, [&](const Use& other) { return areInTheWay(use, other); })) {
            continue;
        }
        add(pass, use);
        uses.push_back(use);
        auto& thing = things_[use.thing];
        const u32 layers = thing.is_image ? thing.image.range().layers : 1;
        for (u32 i = 0; i < thing.written.size(); ++i) {
            thing.written[i] = thing.written[i] || (use.writes && contains(use.range, i / layers, i % layers));
        }
    }
    if (rng_.maybe(0.15F)) {
        pass.keep();
    }
    if (rng_.maybe(0.4F)) {
        pass.overlap();
    }
}

void RandomGraph::declare(Graph& g) {
    makeThings(g);
    const u32 passes = as<u32>(rng_.rngu(1, 30));
    for (u32 i = 0; i < passes; ++i) {
        const f32 kind = rng_.rngf();
        if (kind < 0.4F) {
            fill(g.graphics("Draw", i));
        } else if (kind < 0.75F) {
            fill(g.compute(rng_.maybe() ? Literal{"Compute"} : Literal{"Other"}, i));
        } else {
            fill(g.copy("Copy", i));
        }
    }
}
