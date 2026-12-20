#include <numeric>
#include <string_view>

#include "TestUtils.h"
#include "mle/utils/Hash.h"

/// Files have these numbers inside. The expected ones are from the program xxhsum.
TEST(Hash, IsXxh64) {
    const auto hash = [](std::string_view text, u64 seed = 0) { return hash64({rAs<const u8*>(text.data()), text.size()}, seed); };
    EXPECT_EQ(hash(""), 0xEF46DB3751D8E999ULL);
    EXPECT_EQ(hash("a"), 0xD24EC4F1A98C6E5BULL);
    EXPECT_EQ(hash("abc"), 0x44BC2CF5AD770999ULL);
    EXPECT_EQ(hash("Nobody inspects the spammish repetition"), 0xFBCEA83C8A378BF1ULL);
    EXPECT_EQ(hash("Nobody inspects the spammish repetition", 20), 0x733FA29BD00DAEEFULL);
    Bytes numbers(101);
    std::iota(numbers.begin(), numbers.end(), u8{0});
    EXPECT_EQ(hash64(numbers, max<u64>()), 0x49B1A7087BCDB7BEULL);
}
