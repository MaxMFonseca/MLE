#include <algorithm>
#include <vector>

#include "GpuTest.h"

namespace {
using Type = vk::PhysicalDeviceType;

/// A card that can do everything.
GpuCard madeUp(const std::string& name, Type type = Type::eDiscreteGpu, u64 gigabytes = 8) {
    auto card = Gpu::i().card();
    card.props.deviceName = name;
    card.props.deviceType = type;
    card.memory.memoryHeapCount = 2;
    card.memory.memoryHeaps[0] = {.size = gigabytes << 30U, .flags = vk::MemoryHeapFlagBits::eDeviceLocal};
    card.memory.memoryHeaps[1] = {.size = u64{64} << 30U};
    return card;
}

void expectReason(const GpuCard& card, std::string_view reason) {
    const auto lacks = missing(card);
    ASSERT_EQ(lacks.size(), 1U);
    EXPECT_TRUE(lacks.front().contains(reason)) << lacks.front();
    EXPECT_EQ(bestCard({&card, 1}), nullptr);
    const auto text = whyNoCard({&card, 1});
    EXPECT_TRUE(text.contains(reason) && text.contains(card.name()) && text.contains("newest driver")) << text;
}
}  // namespace

TEST(Card, NamesWhatIsMissing) {
    EXPECT_TRUE(missing(madeUp("Good")).empty());

    auto card = madeUp("Old driver");
    card.props.apiVersion = vk::makeApiVersion(0U, 1U, 2U, 198U);
    expectReason(card, "Vulkan 1.3 (it has 1.2.198)");

    card = madeUp("No feature");
    card.features.v12.scalarBlockLayout = vk::False;
    expectReason(card, "scalarBlockLayout");

    card = madeUp("Small limit");
    card.props.limits.maxImageDimension2D = 4096;
    expectReason(card, "maxImageDimension2D of 8192 (it has 4096)");

    card = madeUp("Small groups of threads");
    card.props.limits.maxComputeWorkGroupInvocations = 128;
    expectReason(card, "maxComputeWorkGroupInvocations of 256 (it has 128)");

    card = madeUp("Threads that can't see each other");
    card.props11.subgroupSupportedOperations = vk::SubgroupFeatureFlagBits::eBasic;
    expectReason(card, "subgroup quad");
    card = madeUp("Only in fragment shaders");
    card.props11.subgroupSupportedStages = vk::ShaderStageFlagBits::eFragment;
    expectReason(card, "subgroup quad");

    card = madeUp("No format");
    card.formats.at(std::to_underlying(Fmt::D32F)) = {};
    expectReason(card, "D32F");

    card = madeUp("No queue for the window");
    card.graphics_family.reset();
    expectReason(card, "drawing in the window");
}

// A message box has to have space for it.
TEST(Card, NamesOnlyTheFirstOfManyThings) {
    auto card = madeUp("Weak");
    card.features.core.features.textureCompressionBC = vk::False;
    card.features.v13.dynamicRendering = vk::False;
    auto text = whyNoCard({&card, 1});
    EXPECT_TRUE(text.contains("textureCompressionBC, dynamicRendering.")) << text;

    card.features = {};
    const auto lacks = missing(card);
    text = whyNoCard({&card, 1});
    EXPECT_TRUE(text.contains(lacks.at(2)) && !text.contains(lacks.at(3))) << text;
    EXPECT_TRUE(text.contains(fmt::format("and {} more things.", lacks.size() - 3))) << text;
}

TEST(Card, TheBestOneIsChosen) {
    std::vector cards = {
        madeUp("Intel UHD 630", Type::eIntegratedGpu, 32), madeUp("GTX 1050", Type::eDiscreteGpu, 4),
        madeUp("GTX 1070", Type::eDiscreteGpu, 8),         madeUp("llvmpipe", Type::eCpu, 64),
        madeUp("Titan", Type::eDiscreteGpu, 24),
    };
    cards.back().features.core.features.textureCompressionBC = vk::False;

    for (u32 i = 0; i < 2; ++i) {
        ASSERT_NE(bestCard(cards), nullptr);
        EXPECT_EQ(bestCard(cards)->name(), "GTX 1070");
        EXPECT_EQ(bestCard(cards, "gtx")->name(), "GTX 1070");
        EXPECT_EQ(bestCard(cards, "1050")->name(), "GTX 1050");
        EXPECT_EQ(bestCard(cards, "intel")->name(), "Intel UHD 630");
        EXPECT_EQ(bestCard(cards, "Titan")->name(), "GTX 1070");  // It cannot do everything.
        EXPECT_EQ(bestCard(cards, "Voodoo")->name(), "GTX 1070");
        std::ranges::reverse(cards);
    }
    std::erase_if(cards, [](const GpuCard& card) { return card.props.deviceType == Type::eDiscreteGpu; });
    EXPECT_EQ(bestCard(cards)->name(), "Intel UHD 630");

    cards = {madeUp("Twin"), madeUp("Twin")};
    EXPECT_EQ(bestCard(cards), &cards.front());  // The system names the one with the monitor first.
}

// Many computers with Linux have llvmpipe too, and a game on it would look broken instead of saying that the driver is.
TEST(Card, TheProcessorIsNoReplacement) {
    std::vector cards = {madeUp("GTX 1060"), madeUp("llvmpipe", Type::eCpu, 64)};
    cards.front().props.apiVersion = vk::makeApiVersion(0U, 1U, 2U, 175U);
    for (const auto* reason : {"GTX 1060 does not support Vulkan 1.3", "No graphics card with Vulkan was found"}) {
        EXPECT_EQ(bestCard(cards), nullptr);
        EXPECT_TRUE(whyNoCard(cards).starts_with(reason)) << whyNoCard(cards);
        for (const auto* card : {bestCard(cards, "llvm"), bestCard(cards, "", true)}) {
            ASSERT_NE(card, nullptr);
            EXPECT_EQ(card->name(), "llvmpipe");
        }
        cards.erase(cards.begin());  // Its driver does not even start.
    }
}
