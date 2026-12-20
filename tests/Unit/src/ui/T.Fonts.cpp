#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "World.h"
#include "mle/core/Files.h"
#include "mle/ui/Fonts.h"
#include "mle/ui/Images.h"
#include "mle/ui/Kerning.h"
#include "mle/ui/Text.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

namespace {
constexpr std::string_view INTER = "mle/fonts/Inter-Regular.ttf";
constexpr std::string_view INTER_BOLD = "mle/fonts/Inter-Bold.ttf";
constexpr f32 UNITS = 2048.0F;  // Of Inter, in its size

class FontsTest : public ::testing::Test {
  protected:
    World world_;

    void SetUp() override { world_.start(); }

    static i32 widthOf(ui::Fonts& fonts, u16 font, char32 code, bool bold = false) {
        return as<i32>(std::lround(fonts.letter(font, bold, code).width * UNITS));
    }
    static i32 kerningOf(ui::Fonts& fonts, u16 font, char32 left, char32 right) {
        return as<i32>(std::lround(fonts.kerning(fonts.letter(font, false, left), fonts.letter(font, false, right)) * UNITS));
    }
};
}  // namespace

// The numbers are those that FreeType and HarfBuzz have for this file.
TEST_F(FontsTest, Inter) {
    ui::Fonts fonts;
    const u16 inter = fonts.find(INTER);
    ASSERT_NE(inter, 0U);
    EXPECT_FLOAT_EQ(fonts.lineHeight(inter) * UNITS, 2478.0F);
    EXPECT_FLOAT_EQ(fonts.ascent(inter) * UNITS, 1984.0F);
    EXPECT_EQ(kerningOf(fonts, inter, 'A', 'V'), -140);
    EXPECT_EQ(kerningOf(fonts, inter, 'T', 'o'), -160);
    EXPECT_EQ(kerningOf(fonts, inter, 'P', '.'), -69);
    EXPECT_EQ(kerningOf(fonts, inter, 'L', 'T'), -197);
    EXPECT_EQ(kerningOf(fonts, inter, 'r', 'y'), 32);
    EXPECT_EQ(kerningOf(fonts, inter, 'f', 'f'), -80);
    EXPECT_EQ(kerningOf(fonts, inter, 'n', 'n'), 0);
    for (const char32 letter : U"aZ0ßéąěőşıłжЩґїĐψΩ€…–„“") {
        const auto found = fonts.letter(inter, false, letter);
        EXPECT_TRUE(letter == 0 || !found.missing) << as<u32>(letter);
        EXPECT_TRUE(letter == 0 || fonts.field(found.face, found.glyph).size.x > 0) << as<u32>(letter);
    }
}

TEST_F(FontsTest, AWordIsAsWideAsItsLettersAndWhatIsBetweenThem) {
    ui::Fonts fonts;
    const u16 inter = fonts.find(INTER);
    const auto width_of_text = [&](std::string_view text) {
        std::vector<ui::Letter> letters;
        ui::readPlain(text, letters);
        ui::Text word;
        word.measure(letters, fonts, inter, false);
        return as<i32>(std::lround(word.longestLine() * UNITS));
    };
    EXPECT_EQ(width_of_text("nnn"), 3 * widthOf(fonts, inter, 'n'));
    EXPECT_EQ(width_of_text("AV"), widthOf(fonts, inter, 'A') + widthOf(fonts, inter, 'V') - 140);
}

TEST_F(FontsTest, BoldLettersAreInTheFileBesideIt) {
    ui::Fonts fonts;
    const u16 inter = fonts.find(INTER);
    const u16 bold = fonts.find(INTER_BOLD);
    EXPECT_NE(widthOf(fonts, inter, 'a', true), widthOf(fonts, inter, 'a'));
    EXPECT_EQ(widthOf(fonts, inter, 'a', true), widthOf(fonts, bold, 'a'));
    EXPECT_EQ(fonts.find(INTER), inter) << "it is loaded once";

    world_.write("game/fonts/Own-Regular.ttf", World::text(std::string{INTER}));
    world_.takeChanged();
    const u16 own = fonts.find("fonts/Own-Regular.ttf");
    EXPECT_EQ(widthOf(fonts, own, 'a', true), widthOf(fonts, inter, 'a')) << "without such a file they are like all others";
    world_.write("game/fonts/Own-Bold.ttf", World::text(std::string{INTER_BOLD}));
    world_.takeChanged();
    EXPECT_TRUE(fonts.reload());
    EXPECT_EQ(widthOf(fonts, own, 'a', true), widthOf(fonts, bold, 'a')) << "until there is one";
    EXPECT_FALSE(fonts.reload()) << "nothing has changed";
}

TEST_F(FontsTest, OtherFontsHelpOut) {
    ui::Fonts fonts;
    const u16 inter = fonts.find(INTER);
    EXPECT_TRUE(fonts.letter(inter, false, U'中').missing);
    EXPECT_TRUE(fonts.setMore({"nothing.ttf", "test"}));
    EXPECT_FALSE(fonts.setMore({"nothing.ttf", "test"}));
    const auto found = fonts.letter(inter, false, U'中');
    EXPECT_FALSE(found.missing);
    EXPECT_EQ(found.width, 0.5F);
    EXPECT_NE(found.face, fonts.letter(inter, false, 'a').face);
    EXPECT_EQ(fonts.kerning(found, fonts.letter(inter, false, 'V')), 0.0F) << "not between two files";
}

TEST_F(FontsTest, AFileIsReadAgain) {
    world_.write("game/fonts/own.ttf", World::text(std::string{INTER}));
    world_.takeChanged();
    ui::Fonts fonts;
    const u16 own = fonts.find("fonts/own.ttf");
    const i32 before = widthOf(fonts, own, 'a');
    world_.write("game/fonts/own.ttf", World::text(std::string{INTER_BOLD}));
    world_.takeChanged();
    EXPECT_TRUE(fonts.reload());
    EXPECT_NE(widthOf(fonts, own, 'a'), before);

    world_.write("game/fonts/own.ttf", "no font");
    world_.takeChanged();
    EXPECT_TRUE(fonts.reload());
    EXPECT_EQ(fonts.letter(own, false, 'a').width, 0.5F) << "it is seen that something is wrong, and nothing crashes";
}

TEST_F(FontsTest, WhatIsNoFont) {
    const auto inter = World::text(std::string{INTER});
    world_.write("game/empty.ttf", "");
    world_.write("game/text.ttf", "This is a text, and by no means a font.");
    world_.write("game/half.ttf", std::string_view{inter}.substr(0, inter.size() / 2));
    world_.takeChanged();
    ui::Fonts fonts;
    EXPECT_EQ(fonts.find("nothing.ttf"), 0U);
    EXPECT_EQ(fonts.find("empty.ttf"), 0U);
    EXPECT_EQ(fonts.find("text.ttf"), 0U);
    EXPECT_EQ(fonts.find("half.ttf"), 0U);
}

TEST_F(FontsTest, ABrokenBoldFileIsLikeNone) {
    world_.write("game/fonts/Own-Regular.ttf", World::text(std::string{INTER}));
    world_.write("game/fonts/Own-Bold.ttf", "no font");
    world_.takeChanged();
    ui::Fonts fonts;
    const u16 own = fonts.find("fonts/Own-Regular.ttf");
    EXPECT_EQ(widthOf(fonts, own, 'a', true), widthOf(fonts, own, 'a'));
}

namespace {
/// A copy of Inter with other bytes in its tables
class DamagedFontsTest : public FontsTest {
  protected:
    std::string good_;
    std::string file_;

    void SetUp() override {
        FontsTest::SetUp();
        file_ = good_ = World::text(std::string{INTER});
    }

    [[nodiscard]] usize entry(std::string_view table) const { return good_.find(table) + 8; }
    [[nodiscard]] usize number(usize place, usize size = 4) const {
        usize n = 0;
        for (usize i = place; i < place + size; ++i) {
            n = n << 8U | as<u8>(good_[i]);
        }
        return n;
    }
    [[nodiscard]] usize begin(std::string_view table) const { return number(entry(table)); }
    [[nodiscard]] usize size(std::string_view table) const { return number(entry(table) + 4); }
    void put(usize place, usize n, usize size) {
        for (usize i = size; i > 0; --i, n >>= 8U) {
            file_[place + i - 1] = as<char>(n & 0xFFU);
        }
    }

    /// Asks for some letters. Returns how wide they are together, and what is between them, or nothing when it is no font.
    std::optional<f32> use() {
        world_.write("game/damaged.ttf", file_);
        file_ = good_;
        world_.takeChanged();
        ui::Fonts fonts;
        const u16 font = fonts.find("damaged.ttf");
        if (font == 0) {
            return std::nullopt;
        }
        f32 sum = fonts.lineHeight(font) + fonts.ascent(font);
        std::optional<ui::Fonts::Letter> last;
        for (const char32 code : {U'A', U'V', U'T', U'o', U'é', U'Ж', U'…', U'中', char32{0xFFFF}, char32{0x1F600}, char32{0x10FFFF}}) {
            const auto letter = fonts.letter(font, false, code);
            sum += letter.width + (last ? fonts.kerning(*last, letter) : 0.0F);
            last = letter;
        }
        return sum;
    }
};
}  // namespace

TEST_F(DamagedFontsTest, NumbersThatPointOutOfTheFile) {
    ASSERT_TRUE(use());
    const usize cmap = begin("cmap");
    for (usize i = 0; i < number(cmap + 2, 2); ++i) {
        put(cmap + 4 + i * 8 + 4, 0x7FFF'FFFFU, 4);
    }
    use();
    for (usize i = 0; i < number(cmap + 2, 2); ++i) {
        const usize table = cmap + number(cmap + 4 + i * 8 + 4);
        if (number(table, 2) == 12) {
            put(table + 16 + 8, 0x7000'0000U, 4);  // The first glyph of the first letters
        } else if (number(table, 2) == 4) {
            put(table + 6, 0xFFFFU, 2);
        }
    }
    use();
    for (const std::string_view table : {"head", "hhea", "maxp", "cmap", "hmtx"}) {
        put(entry(table), good_.size(), 4);
        put(entry(table) + 4, 0, 4);
        const auto sum = use();
        EXPECT_TRUE(!sum || table == "hmtx") << table << " is empty and at the end of the file";
    }
    put(begin("head") + 18, 0, 2);
    EXPECT_FALSE(use()) << "a font without a size";
    put(begin("hhea") + 34, 0, 2);
    EXPECT_FALSE(use()) << "no glyph has a width";
}

TEST_F(DamagedFontsTest, AnyBytes) {
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    int fonts = 0;
    for (int i = 0; i < 300; ++i) {
        for (const std::string_view table : {"head", "hhea", "maxp", "cmap", "hmtx", "GPOS"}) {
            for (int k = 0; k < 3; ++k) {
                file_[begin(table) + random() % std::min<usize>(size(table), k == 0 ? 40 : size(table))] = as<char>(random() & 0xFFU);
            }
        }
        const auto sum = use();
        fonts += sum ? 1 : 0;
        EXPECT_TRUE(!sum || std::isfinite(*sum));
    }
    EXPECT_GT(fonts, 50);
}

// The numbers of the letters, where their outlines begin, and the outlines themselves
TEST_F(DamagedFontsTest, OutlinesOfAnyBytes) {
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    int made = 0;
    for (int i = 0; i < 150; ++i) {
        for (int k = 0; k < 200; ++k) {
            file_[begin("glyf") + random() % size("glyf")] = as<char>(random() & 0xFFU);
            file_[begin("loca") + random() % size("loca")] = as<char>(random() & 0xFFU);
        }
        if (i % 4 == 0) {
            const usize table = entry(i % 8 == 0 ? "glyf" : "loca");
            put(table, good_.size() - random() % 2'000, 4);
            put(table + 4, 0, 4);
        }
        if (i % 5 == 0) {
            put(begin("head") + 18, 16, 2);  // Units in the size of the font, so that every letter is huge
        }
        world_.write("game/damaged.ttf", file_);
        file_ = good_;
        world_.takeChanged();
        ui::Fonts fonts;
        const u16 font = fonts.find("damaged.ttf");
        ASSERT_NE(font, 0U);
        const u16 face = fonts.letter(font, false, 'A').face;
        for (int k = 0; k < 40; ++k) {
            const auto field = fonts.field(face, random() % 3'000);
            EXPECT_LE(std::max(field.size.x, field.size.y), 512U);
            if (field.size.x > 0 && k < 4) {
                const auto pixels = field.make();
                EXPECT_TRUE(pixels.empty() || pixels.size() == usize{field.size.x} * field.size.y);
                made += pixels.empty() ? 0 : 1;
            }
        }
    }
    EXPECT_GT(made, 150);
}

// A letter can be made of others, like é. Here it is made of itself.
TEST_F(DamagedFontsTest, ALetterThatIsAPartOfItself) {
    ui::Fonts fonts;
    const u16 font = fonts.find(INTER);
    const auto letter = fonts.letter(font, false, U'é');
    ASSERT_GT(fonts.field(letter.face, letter.glyph).size.x, 0U);
    const usize outline = begin("glyf") + number(begin("loca") + usize{letter.glyph} * 4);
    ASSERT_EQ(number(outline, 2), 0xFFFFU) << "It has parts.";
    put(outline + 10 + 2, letter.glyph, 2);
    world_.write("game/damaged.ttf", file_);
    world_.takeChanged();
    const auto broken = fonts.letter(fonts.find("damaged.ttf"), false, U'é');
    EXPECT_EQ(fonts.field(broken.face, broken.glyph).size.x, 0U);
}

TEST_F(FontsTest, KerningOfABrokenFileIsNoCrash) {
    const auto file = World::text(std::string{INTER});
    const std::vector<u8> good{file.begin(), file.end()};
    const std::string_view name = "GPOS";
    const auto entry = as<usize>(std::ranges::search(good, name).begin() - good.begin());
    const auto number_at = [&](usize place) {
        return usize{good[place]} << 24U | usize{good[place + 1]} << 16U | usize{good[place + 2]} << 8U | good[place + 3];
    };
    const usize begin = number_at(entry + 8);
    const usize size = number_at(entry + 12);

    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    i32 sum = 0;
    for (int i = 0; i < 1'000; ++i) {
        // Only this table, so that each round is fast.
        std::vector<u8> data{good.begin() + as<i64>(begin), good.begin() + as<i64>(begin + size)};
        data.resize(i % 2 == 0 ? data.size() : random() % data.size());
        for (int k = 0; k < 20 && !data.empty(); ++k) {
            data[random() % std::min<usize>(data.size(), k % 2 == 0 ? 200 : data.size())] = as<u8>(random());
        }
        const ui::Kerning kerning{data, 0};
        for (int k = 0; k < 20; ++k) {
            sum += kerning.between(random() % 3'000, random() % 3'000);
        }
    }
    EXPECT_NE(sum, 0);
}

TEST_F(FontsTest, Pictures) {
    world_.write("game/a.png", png(64, 32));
    world_.write("game/text.png", "no picture");
    world_.takeChanged();
    ui::Images images;
    const u32 a = images.find("a.png");
    ASSERT_NE(a, 0U);
    EXPECT_EQ(images.find("a.png"), a);
    EXPECT_EQ(images.size(a), vec2f(64.0F, 32.0F));
    EXPECT_EQ(images.name(a), "a.png");
    EXPECT_EQ(images.find("text.png"), 0U);
    world_.write("game/old.png", png(8, 4));
    world_.write("game/old.png.cooked", "of another version of the engine");
    world_.takeChanged();
    EXPECT_EQ(images.size(images.find("old.png")), vec2f(8.0F, 4.0F));
    EXPECT_EQ(images.find("nothing.png"), 0U);
    EXPECT_FALSE(images.reload());

    world_.write("game/a.png", png(64, 48));
    world_.write("game/text.png", png(5, 5));
    world_.takeChanged();
    EXPECT_TRUE(images.reload());
    EXPECT_EQ(images.size(a), vec2f(64.0F, 48.0F));
    EXPECT_NE(images.find("text.png"), 0U);
    world_.remove("game/a.png");
    world_.takeChanged();
    EXPECT_TRUE(images.reload());
    EXPECT_EQ(images.find("a.png"), 0U);
}
