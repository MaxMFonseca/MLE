#include "TestUtils.h"
#include "mle/utils/Enum.h"
#include "mle/utils/Flags.h"

namespace mle {
enum class Fruit : u8 { APPLE, PEAR = 5, PLUM, LAST = 63 };

enum class Large : u8 { FIRST, FAR = 100 };
template <>
inline constexpr usize ENUM_LIMIT<Large> = 128;

struct Outer {
    enum class Nested : i8 { FIRST, SECOND };
};

MLE_FLAGS_BEGIN(TestMod, u8)
MLE_FLAG(TestMod, SHIFT)
MLE_FLAG(TestMod, CTRL)
MLE_FLAG(TestMod, ALT)
MLE_FLAGS_END(TestMod);
}  // namespace mle

namespace game {
MLE_FLAGS_BEGIN(Trait, u8)
MLE_FLAG(Trait, FAST)
MLE_FLAG(Trait, STRONG)
MLE_FLAGS_END(Trait);
}  // namespace game

namespace {
enum class FileLocal : u8 { FIRST, SECOND };
}  // namespace

TEST(Enum, KnowsItsNames) {
    EXPECT_EQ(enumName(Fruit::APPLE), "APPLE");
    EXPECT_EQ(enumName(Fruit::PLUM), "PLUM");
    EXPECT_EQ(enumName(Fruit::LAST), "LAST");
    EXPECT_EQ(enumName(Outer::Nested::SECOND), "SECOND");
    EXPECT_EQ(enumName(FileLocal::SECOND), "SECOND");
    static_assert(enumName(Fruit::PEAR) == "PEAR");
}

TEST(Enum, HasNoNameForOtherNumbers) {
    EXPECT_EQ(enumName(as<Fruit>(1)), "?");
    EXPECT_EQ(enumName(as<Fruit>(200)), "?");
    EXPECT_EQ(enumName(as<FileLocal>(2)), "?");
    EXPECT_EQ(enumName(as<Outer::Nested>(-1)), "?");
}

TEST(Enum, IsFoundByName) {
    EXPECT_EQ(enumFrom<Fruit>("pear"), Fruit::PEAR);
    EXPECT_EQ(enumFrom<Fruit>("PEAR"), Fruit::PEAR);
    EXPECT_EQ(enumFrom<Large>("far"), Large::FAR);
    EXPECT_FALSE(enumFrom<Fruit>("pea").has_value());
    EXPECT_FALSE(enumFrom<Fruit>("pears").has_value());
    EXPECT_FALSE(enumFrom<Fruit>("").has_value());
    EXPECT_FALSE(enumFrom<Fruit>("?").has_value());
}

TEST(Enum, PrintsItsName) {
    EXPECT_EQ(fmt::format("{} {:>5}", Fruit::PEAR, Fruit::PLUM), "PEAR  PLUM");
}

TEST(Flags, AreASet) {
    TestModFlags f = TestModFlagBits::SHIFT | TestModFlagBits::ALT;
    EXPECT_EQ(f.get(), 0b101);
    EXPECT_TRUE(f.have(TestModFlagBits::ALT));
    EXPECT_FALSE(f.have(TestModFlagBits::CTRL));
    EXPECT_TRUE(f.any(TestModFlagBits::CTRL | TestModFlagBits::ALT));
    EXPECT_FALSE(f.all(TestModFlagBits::CTRL | TestModFlagBits::ALT));

    f.set(TestModFlagBits::CTRL);
    f.clear(TestModFlagBits::SHIFT);
    f.toggle(TestModFlagBits::ALT);
    EXPECT_EQ(f, TestModFlags{TestModFlagBits::CTRL});
    f |= TestModFlagBits::SHIFT;
    EXPECT_EQ(f, TestModFlagBits::SHIFT | TestModFlagBits::CTRL);
    EXPECT_EQ(f & (TestModFlagBits::CTRL | TestModFlagBits::ALT), TestModFlags{TestModFlagBits::CTRL});
    EXPECT_EQ(f ^ (TestModFlagBits::CTRL | TestModFlagBits::ALT), TestModFlagBits::SHIFT | TestModFlagBits::ALT);
    EXPECT_TRUE(f);
    f.clear();
    EXPECT_FALSE(f);
    EXPECT_TRUE(f.none());
}

TEST(Flags, PrintTheirNames) {
    EXPECT_EQ(fmt::format("{}", TestModFlagBits::SHIFT | TestModFlagBits::ALT), "SHIFT | ALT");
    EXPECT_EQ(fmt::format("{}", TestModFlags{}), "0");
    EXPECT_EQ(fmt::format("{}", TestModFlagBits::CTRL), "CTRL");
    EXPECT_EQ(enumFrom<TestModFlagBits>("alt"), TestModFlagBits::ALT);
    EXPECT_EQ(enumName(as<TestModFlagBits>(3)), "?");  // Two at once
    EXPECT_EQ(fmt::format("{}", game::TraitFlagBits::FAST | game::TraitFlagBits::STRONG), "FAST | STRONG");
}
