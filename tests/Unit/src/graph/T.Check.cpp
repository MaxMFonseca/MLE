#include <algorithm>
#include <span>
#include <type_traits>

#include "GraphTest.h"

// Random graphs and what the card makes of them are in tests/Gpu.

// Many stages meet here, and no barrier does what another one does already. Each bit of each of them is taken away once.
TEST(Check, NoticesEveryBitThatIsMissing) {
    const auto numbers = fakeBuffer("Numbers", true);
    const auto seeds = fakeBuffer("Seeds");
    GpuFrame frame;
    GraphCache cache;
    Graph g{frame, cache};
    const auto image = g.image("Image", {.format = Fmt::RGBA8, .extent = {8, 8}});
    const auto buffer = g.import(*numbers);
    g.compute("Fill").read(g.import(*seeds)).write(image).write(buffer);
    g.compute("Change").readWrite(image).readWrite(buffer);
    // These read at the same time.
    g.compute("Look", 0).sample(image).read(buffer).keep();
    g.graphics("Look", 1).sample(image).read(buffer).keep();
    g.copy("Copy").to(image).to(buffer);
    g.copy("Log").from(image).keep();
    // The second one gets the place of the first one.
    g.compute("Sort").write(g.buffer("Keys", 64)).keep();
    g.compute("Sort").write(g.buffer("Values", 64)).keep();

    auto& plan = cache.plan_;
    plan.build(cache.desc_);
    ASSERT_EQ(cache.checker_.check(cache.desc_, plan), "");
    std::string harmless;
    const auto drop_each_bit = [&](auto& bits, const char* what) {
        using Bits = std::remove_reference_t<decltype(bits)>;
        const auto good = static_cast<typename Bits::MaskType>(bits);
        for (auto rest = good; rest != 0; rest &= rest - 1) {
            const Bits bit{rest & (~rest + 1)};
            bits = Bits{good} & ~bit;
            if (cache.checker_.check(cache.desc_, plan).empty()) {
                harmless += fmt::format("{} {}\n", what, vk::to_string(bit));
            }
        }
        bits = Bits{good};
    };
    for (auto& barrier : plan.barriers_) {
        drop_each_bit(barrier.src.stages, "from the stage");
        drop_each_bit(barrier.src.access, "from the access");
        drop_each_bit(barrier.dst.stages, "to the stage");
        drop_each_bit(barrier.dst.access, "to the access");
    }
    EXPECT_EQ(harmless, "");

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
