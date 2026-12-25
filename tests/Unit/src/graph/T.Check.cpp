#include <algorithm>
#include <array>
#include <map>
#include <span>
#include <type_traits>
#include <utility>

#include "GraphTest.h"

namespace {
constexpr u64 SEEDS = 200;
}  // namespace

// The plan, the checker and the slow judge know nothing of each other, so all three have to agree.
TEST(Check, RandomGraphsAreRight) {
    usize barriers = 0;
    usize steps = 0;
    for (u64 seed = 1; seed <= SEEDS; ++seed) {
        GpuFrame frame;
        GraphCache cache;
        RandomGraph random{seed};
        Graph g{frame, cache};
        random.declare(g);
        cache.plan_.build(cache.desc_);
        ASSERT_EQ(cache.checker_.check(cache.desc_, cache.plan_), "") << "seed " << seed << "\n" << cache.plan_.toText(cache.desc_);
        ASSERT_EQ(judge(cache.desc_, cache.plan_), "") << "seed " << seed << "\n" << cache.plan_.toText(cache.desc_);
        barriers += cache.plan_.barriers_.size();
        steps += cache.plan_.steps.size();
    }
    fmt::print("{} random graphs with {} passes and {} barriers\n", SEEDS, steps, barriers);
}

namespace {
/// Takes one random bit away. False when there is none.
template <typename Bits>
bool dropBit(RNG& rng, Bits& bits) {
    using Mask = typename Bits::MaskType;
    std::vector<Mask> all;
    for (Mask rest = static_cast<Mask>(bits); rest != 0; rest &= rest - 1) {
        all.push_back(rest & (~rest + 1));
    }
    if (all.empty()) {
        return false;
    }
    bits = Bits{as<Mask>(static_cast<Mask>(bits) & ~all[rng.rngu(0, all.size() - 1)])};
    return true;
}

/// Makes a plan worse at one random place and says what is missing now, or nothing when it did not work out this time.
/// `changed` is the barrier that is different, or null.
std::string damage(RNG& rng, const GraphDesc& desc, GraphPlan& plan, const GraphPlan::Barrier*& changed) {
    const auto any = [&rng](const auto& list) { return as<u32>(rng.rngu(0, list.size() - 1)); };
    auto& barrier = plan.barriers_[any(plan.barriers_)];
    const auto other_layout = [&](vk::ImageLayout& layout) {
        constexpr std::array LAYOUTS = {vk::ImageLayout::eUndefined, vk::ImageLayout::eGeneral, vk::ImageLayout::eReadOnlyOptimal,
                                        vk::ImageLayout::eTransferDstOptimal};
        const auto old = std::exchange(layout, LAYOUTS.at(any(LAYOUTS)));
        return barrier.slot != NO_INDEX && old != layout;
    };
    changed = &barrier;
    const u64 kind = rng.rngu(0, 9);
    switch (kind) {
        case 0:
            barrier.src = barrier.dst = {};
            barrier.to = barrier.from;
            return "a barrier";
        case 1:
            return dropBit(rng, barrier.src.stages) ? "a stage before" : "";
        case 2:
            return dropBit(rng, barrier.src.access) ? "an access before" : "";
        case 3:
            return dropBit(rng, barrier.dst.stages) ? "a stage after" : "";
        case 4:
            return dropBit(rng, barrier.dst.access) ? "an access after" : "";
        case 5:
            return other_layout(barrier.from) ? "the old layout" : "";
        case 6:
            return other_layout(barrier.to) ? "the new layout" : "";
        default:
            break;
    }
    changed = nullptr;
    if (kind == 7) {
        for (u32 use = any(plan.stored); use < plan.stored.size(); ++use) {
            const auto access = desc.uses[use].access;
            if ((access == GraphAccess::COLOR || access == GraphAccess::DEPTH) && std::exchange(plan.stored[use], 0) != 0) {
                return "the pixels of a target";
            }
        }
        return "";
    }
    if (kind == 8 && !plan.steps.empty()) {
        // What this pass needed happens before the next one.
        const auto step = as<isize>(any(plan.steps));
        plan.steps.erase(plan.steps.begin() + step);
        plan.batches_.erase(plan.batches_.begin() + step + 2);
        return "a pass";
    }
    // Two images share a place, although both are needed.
    const u32 image = any(desc.resources);
    const u32 old = plan.slot_of[image];
    for (u32 other = 0; other < desc.resources.size(); ++other) {
        const u32 slot = plan.slot_of[other];
        const bool temporary = !desc.resources[image].external && !desc.resources[other].external;
        if (temporary && slot != old && slot != NO_INDEX && old != NO_INDEX && desc.resources[image].image == desc.resources[other].image) {
            plan.slot_of[image] = slot;
            plan.slots[slot].use |= plan.slots[old].use;
            return "a place of its own";
        }
    }
    return "";
}
}  // namespace

TEST(Check, NoticesEveryMistakeOfAPlan) {
    struct Count {
        usize wrong = 0;
        usize missed = 0;
        usize harmless = 0;
        usize false_alarms = 0;
    };
    std::map<std::string, Count> counts;
    for (u64 seed = 1; seed <= SEEDS; ++seed) {
        GpuFrame frame;
        GraphCache cache;
        RandomGraph random{seed};
        Graph g{frame, cache};
        random.declare(g);
        cache.plan_.build(cache.desc_);
        const auto good = cache.plan_;
        RNG rng{seed};
        for (u32 i = 0; i < 6; ++i) {
            cache.plan_ = good;
            const GraphPlan::Barrier* changed = nullptr;
            const auto what = damage(rng, cache.desc_, cache.plan_, changed);
            if (what.empty()) {
                continue;
            }
            const auto found = cache.checker_.check(cache.desc_, cache.plan_);
            const auto truth = judge(cache.desc_, cache.plan_, changed);
            auto& count = counts[what];
            if (truth.empty()) {
                ++count.harmless;
                count.false_alarms += found.empty() ? 0 : 1;  // It may be more strict than a card.
            } else {
                ++count.wrong;
                count.missed += found.empty() ? 1 : 0;
                EXPECT_NE(found, "") << "seed " << seed << ", without " << what << ": " << truth << "\n" << cache.plan_.toText(cache.desc_);
            }
        }
    }
    for (const auto& [what, count] : counts) {
        fmt::print("Without {}: {} plans were wrong and {} of them not noticed, {} were still right and {} of them refused\n", what, count.wrong, count.missed,
                   count.harmless, count.false_alarms);
    }
}

// Many stages meet here, which random graphs do too rarely. So every bit counts, and each of them is taken away once.
TEST(Check, NoticesEveryBitThatIsMissing) {
    const auto numbers = fakeBuffer("Numbers", true);
    GpuFrame frame;
    GraphCache cache;
    Graph g{frame, cache};
    const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {8, 8}});
    const auto buffer = g.import(*numbers);
    g.compute("Old").read(buffer).keep();
    g.compute("Fill").write(image).write(buffer);
    // These write at the same time,
    g.compute("Part", 0).readWrite(image).readWrite(buffer).overlap();
    g.compute("Part", 1).readWrite(image).readWrite(buffer).overlap();
    // but not at the same time as these,
    g.compute("Other part", 0).readWrite(image).readWrite(buffer).overlap();
    g.compute("Other part", 1).readWrite(image).readWrite(buffer).overlap();
    // and these read at the same time.
    g.compute("Look", 0).sample(image).read(buffer).keep();
    g.graphics("Look", 1).sample(image).read(buffer).index(buffer).indirect(buffer).keep();
    g.copy("Copy").to(image).to(buffer);
    g.copy("Log").from(image).keep();
    // The second one gets the place of the first one, and has to wait although both may overlap.
    g.compute("Sort").write(g.buffer("Keys", 64)).overlap().keep();
    g.compute("Sort").write(g.buffer("Values", 64)).overlap().keep();

    auto& plan = cache.plan_;
    plan.build(cache.desc_);
    ASSERT_EQ(cache.checker_.check(cache.desc_, plan), "");
    usize needed = 0;
    usize all = 0;
    const auto drop_each_bit = [&](auto& bits, const GraphPlan::Barrier& barrier) {
        using Bits = std::remove_reference_t<decltype(bits)>;
        const auto good = static_cast<typename Bits::MaskType>(bits);
        for (auto rest = good; rest != 0; rest &= rest - 1) {
            bits = Bits{good & ~(rest & (~rest + 1))};
            const auto truth = judge(cache.desc_, plan, &barrier);
            EXPECT_TRUE(truth.empty() || !cache.checker_.check(cache.desc_, plan).empty()) << truth << "\n" << plan.toText(cache.desc_);
            needed += truth.empty() ? 0 : 1;
            ++all;
        }
        bits = Bits{good};
    };
    for (auto& barrier : plan.barriers_) {
        drop_each_bit(barrier.src.stages, barrier);
        drop_each_bit(barrier.src.access, barrier);
        drop_each_bit(barrier.dst.stages, barrier);
        drop_each_bit(barrier.dst.access, barrier);
    }
    fmt::print("{} of {} bits are needed\n", needed, all);

    // "All commands" are those of the card.
    auto& for_cpu = plan.barriers_.back().dst;
    ASSERT_EQ(for_cpu.stages, vk::PipelineStageFlagBits2::eHost);
    for_cpu = {vk::PipelineStageFlagBits2::eAllCommands, vk::AccessFlagBits2::eMemoryRead};
    EXPECT_EQ(cache.checker_.check(cache.desc_, plan), "at the end, 'Numbers': the CPU does not wait for it\n");
}

// What the random ones never get
TEST(Check, NoticesPlansThatMakeNoSense) {
    GpuFrame frame;
    GraphCache cache;
    Graph g{frame, cache};
    const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {8, 8}});
    const auto other = g.image("Other", {.format = Fmt::RGBA8, .extent = {4, 4}});
    g.compute("Write").write(image).write(other);
    g.compute("Read").sample(image).sample(other).keep();
    auto& plan = cache.plan_;
    auto& desc = cache.desc_;
    plan.build(desc);
    const auto good = plan;
    const auto expect = [&](const std::string& what) {
        const auto found = cache.checker_.check(desc, plan);
        EXPECT_TRUE(found.contains(what)) << found;
        plan = good;
    };
    std::ranges::reverse(plan.steps);
    expect("the passes run in another order than they were declared");
    plan.slot_of[0] = NO_INDEX;
    expect("pass 'Write', 'Image': nothing real is there that can be used like this");
    plan.slots[1].use = {};
    expect("pass 'Write', 'Other': nothing real is there that can be used like this");
    plan.slot_of[0] = plan.slot_of[1];
    expect("pass 'Write', 'Image': it cannot be in the place of 'Other'");
    plan.barriers_.push_back(plan.barriers_.back());
    std::ranges::for_each(std::span{plan.batches_}.last(2), [](u32& end) { ++end; });
    expect("pass 'Read', 'Other': two barriers at once");
    desc.uses.front().access = GraphAccess::READ_WRITE;
    expect("pass 'Write', 'Image': the pass needs it, but nobody has written it");
    desc.uses.back().resource = 0;
    desc.uses.back().access = GraphAccess::WRITE;
    expect("pass 'Read', 'Image': the pass writes it and uses it once more at the same time");
}

// Something that stays needs a place of its own, and has to be ready for the next frame.
TEST(Check, NoticesWhenAnImportIsNotReadyAfterTheFrame) {
    const auto numbers = fakeBuffer("Numbers");
    const auto picture = fakeImage("Picture", {.format = Fmt::RGBA8, .extent = {8, 8}});
    GpuFrame frame;
    GraphCache cache;
    Graph g{frame, cache};
    g.compute("Write").write(g.buffer("Temporary", numbers->size())).keep();
    g.compute("Result").write(g.import(*numbers)).write(g.import(*picture));
    auto& plan = cache.plan_;
    const auto good = planOf(g);

    plan.slot_of[1] = plan.slot_of[0];
    EXPECT_EQ(cache.checker_.check(cache.desc_, plan), "pass 'Result', 'Numbers': it cannot be in the place of 'Temporary'\n");
    plan = good;
    plan.barriers_.back().dst = {vk::PipelineStageFlagBits2::eHost, vk::AccessFlagBits2::eHostRead};
    EXPECT_EQ(cache.checker_.check(cache.desc_, plan), "at the end, 'Picture': the next frame does not wait for the change of its layout\n");
}
