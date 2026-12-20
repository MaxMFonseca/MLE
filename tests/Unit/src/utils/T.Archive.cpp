#include <gtest/gtest.h>

#include <bit>
#include <string>
#include <vector>

#include "mle/utils/Archive.h"

using namespace mle;

namespace {
enum class Kind : u8 { HAT, RING, ROBE };

struct Item {
    Kind kind{};
    u16 count = 0;

    void fields(this auto& self, auto& archive) { archive(atMost(self.kind, Kind::ROBE), self.count); }
    bool operator==(const Item&) const = default;
};
struct Bag {
    std::string owner{};
    vec2f pos{};
    quat turn{1, 0, 0, 0};
    i64 gold = 0;
    f64 seconds = 0.0;
    bool is_open = false;
    u32 slots = 0;
    std::vector<Item> items{};
    Bytes rest{};

    void fields(this auto& self, auto& archive) {
        archive(atMost(self.owner, 20), self.pos, self.turn, self.gold, self.seconds, self.is_open, atMost(self.slots, 40), atMost(self.items, 300), self.rest);
    }
    bool operator==(const Bag&) const = default;
};

Bag full() {
    return {.owner = "Lïrei",
            .pos = {1.5F, -2.0F},
            .turn = {0.5F, 0.5F, -0.5F, 0.5F},
            .gold = -5'000'000'000,
            .seconds = 0.1,
            .is_open = true,
            .slots = 40,
            .items = std::vector<Item>(200, Item{.kind = Kind::ROBE, .count = 65'535}),
            .rest = {0, 255}};
}

template <typename T>
bool accepts(const auto& written, auto most) {
    const Bytes bytes = toBytes(written);
    Reader reader{bytes};
    T value{};
    reader(atMost(value, most));
    EXPECT_TRUE(reader.done() || value == T{});
    return reader.done();
}
}  // namespace

TEST(Archive, WhatIsWrittenComesBack) {
    const Bag bag = full();
    EXPECT_EQ(fromBytes<Bag>(toBytes(bag)), bag);
}

TEST(Archive, TooFewAndTooManyBytesAreMistakes) {
    Bytes bytes = toBytes(full());
    for (usize size = 0; size < bytes.size(); ++size) {
        ASSERT_EQ(fromBytes<Bag>(std::span{bytes}.first(size)), std::nullopt) << size;
    }
    bytes.push_back(0);
    EXPECT_EQ(fromBytes<Bag>(bytes), std::nullopt);
}

TEST(Archive, WhatCannotBeIsAMistake) {
    EXPECT_EQ(fromBytes<bool>(Bytes{1}), true);
    EXPECT_EQ(fromBytes<bool>(Bytes{2}), std::nullopt);
    EXPECT_TRUE(accepts<Kind>(u8{2}, Kind::ROBE));
    EXPECT_FALSE(accepts<Kind>(u8{3}, Kind::ROBE));
    EXPECT_TRUE(accepts<u32>(40U, 40));
    EXPECT_FALSE(accepts<u32>(41U, 40));
    EXPECT_FALSE(accepts<i32>(-1, 40));
    EXPECT_TRUE(accepts<std::string>(std::string{"abc"}, 3));
    EXPECT_FALSE(accepts<std::string>(std::string{"abc"}, 2));

    EXPECT_EQ(fromBytes<f32>(toBytes(max<f32>())), max<f32>());
    EXPECT_EQ(fromBytes<f32>(toBytes(nan<f32>())), std::nullopt);
    EXPECT_EQ(fromBytes<f64>(toBytes(-inf<f64>())), std::nullopt);
    EXPECT_EQ(fromBytes<vec3f>(toBytes(vec3f{0, 0, inf<f32>()})), std::nullopt);
    EXPECT_EQ(fromBytes<quat>(toBytes(quat{0, 0, nan<f32>(), 0})), std::nullopt);
}

TEST(Archive, NothingIsReadAfterAMistake) {
    const Bytes bytes{2, 7, 0, 0, 0, 1, 0, 0, 0, 7, 7, 7, 7};
    Reader reader{bytes};
    bool is_open = true;
    u32 number = 5;
    std::string text = "before";
    std::vector<u32> list{1, 2, 3};
    reader(is_open, number, text, list);
    EXPECT_FALSE(reader.ok());
    EXPECT_FALSE(is_open);
    EXPECT_EQ(number, 0);
    EXPECT_EQ(text, "");
    EXPECT_TRUE(list.empty());
}

TEST(Archive, AWrongSizeTakesNoMemory) {
    const Bytes bytes{0xFF, 0xFF, 0xFF, 0xFF, 1, 2, 3};  // 4,294,967,295 elements
    Reader as_list{bytes};
    std::vector<u32> list;
    as_list(list);
    EXPECT_FALSE(as_list.ok());
    EXPECT_LT(list.capacity(), 100);

    Reader as_text{bytes};
    std::string text;
    as_text(text);
    EXPECT_FALSE(as_text.ok());
    EXPECT_LT(text.capacity(), 100);
}
