#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <cmath>
#include <expected>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "mle/ui/Fonts.h"
#include "mle/ui/Text.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/utils/Utils.h"

using namespace mle;
using ui::Letter;
using ui::Text;

namespace {
/// Texts in the font for tests with the size 20: a letter is 10 units wide, a line 24 high.
class TextTest : public ::testing::Test {
  protected:
    ui::Fonts fonts_;
    std::vector<Letter> letters_;
    Text text_;

    /// The lines with | between them, and *95 behind them when the letters have 95 % of their size
    std::string lines(std::string_view text, const Text::Room& room) {
        ui::readPlain(text, letters_);
        text_.measure(letters_, fonts_, ui::Fonts::TEST_FONT, false);
        text_.breakLines(room);
        return shown();
    }
    [[nodiscard]] std::string shown() const {
        std::string all;
        for (usize i = 0; i < text_.lines().size(); ++i) {
            all += (i == 0 ? "" : "|") + lineOf(i);
        }
        return all + (text_.shrink() < 1.0F ? fmt::format("*{}", std::lround(text_.shrink() * 100.0F)) : "");
    }
    [[nodiscard]] std::string lineOf(usize number) const {
        const auto& line = text_.lines()[number];
        std::u32string all;
        for (const auto& place : text_.places().subspan(line.begin, line.end - line.begin)) {
            all += place.code;
        }
        return toUtf8(all) + (line.tail != 0 ? toUtf8(std::u32string{line.tail}) : "");
    }
};
}  // namespace

TEST_F(TextTest, ALineEndsWhereItIsAllowed) {
    EXPECT_EQ(lines("one two three", {.width = 130.0F}), "one two three");
    EXPECT_EQ(lines("one two three", {.width = 80.0F}), "one two|three");
    EXPECT_EQ(lines("one two three", {.width = 70.0F}), "one two|three") << "the space behind it needs no room";
    EXPECT_EQ(lines("one   two", {.width = 50.0F}), "one|two");
    EXPECT_EQ(lines("a well-known one", {.width = 70.0F}), "a well-|known|one");
    EXPECT_EQ(lines("a\u00A0b c", {.width = 40.0F}), "a\u00A0b|c") << "a no-break space is a letter";
    EXPECT_EQ(lines("one\ntwo\n\nthree\n", {}), "one|two||three|");
    EXPECT_EQ(lines("", {.width = 50.0F}), "");
}

TEST_F(TextTest, AHyphenOnlyEndsALineInsideOfAWord) {
    EXPECT_EQ(lines("a -5 b", {.width = 30.0F}), "a|-5|b") << "not behind the first letter";
    EXPECT_EQ(lines("ab- cd", {.width = 30.0F}), "ab-|cd");
    EXPECT_EQ(lines("abc--def", {.width = 50.0F}), "abc--|def");
}

TEST_F(TextTest, ASoftHyphenIsOnlySeenAtTheEndOfALine) {
    const std::string word = "Donau\u00ADdampf\u00ADschiff";
    EXPECT_EQ(lines(word, {}), word);
    EXPECT_FLOAT_EQ(text_.longestLine() * 20.0F, 160.0F);
    EXPECT_FLOAT_EQ(text_.longestPiece() * 20.0F, 60.0F) << "with its hyphen";
    EXPECT_EQ(lines(word, {.width = 60.0F}), "Donau-|dampf-|schiff");
    EXPECT_EQ(lines(word, {.width = 110.0F}), "Donau\u00ADdampf-|schiff");
    EXPECT_EQ(lines("dig\u00ADkeits", {.width = 26.25F}), "di-|g-|ke-|its*75") << "\"dig\" would fit, but not its hyphen";
    EXPECT_EQ(lines("ab\u00ADcd ef", {.width = 45.0F}), "ab\u00ADcd|ef") << "the word fits, only with a hyphen behind \"ab\" it would not";
}

TEST_F(TextTest, LettersGetSmallerSoThatAWordFits) {
    EXPECT_EQ(lines("abcdefghij", {.width = 100.0F}), "abcdefghij");
    EXPECT_EQ(lines("abcdefghij", {.width = 96.0F}), "abcdefghij*95");
    EXPECT_EQ(lines("abcdefghij", {.width = 75.0F}), "abcdefghij*75");
    EXPECT_EQ(lines("abcdefghij", {.width = 74.0F}), "abcdefgh-|ij*75") << "smaller they do not get";
    EXPECT_EQ(lines("abcdefghij", {.width = 1.0F}), "a|b|c|d|e|f|g|h|i|j*75") << "at least one letter";
    EXPECT_EQ(lines("ab cde", {.width = 0.0F}), "a|b|c|d|e*75");
}

TEST_F(TextTest, OrThatThereAreNotTooManyLines) {
    EXPECT_EQ(lines("ab cd ef gh", {.width = 60.0F, .max_lines = 2}), "ab cd|ef gh");
    EXPECT_EQ(lines("ab cd ef gh", {.width = 50.0F, .max_lines = 1}), "ab cd\u2026*75") << "50 units are 6 letters now";
    EXPECT_EQ(lines("abc def", {.width = 60.0F, .max_lines = 1}), "abc def*85");
    EXPECT_EQ(lines("ab cd ef", {.width = 50.0F, .height = 48.0F}), "ab cd|ef") << "two lines of 24";
    EXPECT_EQ(lines("ab cd ef gh ij kl", {.width = 50.0F, .height = 48.0F}), "ab cd|ef gh\u2026*75");
    EXPECT_EQ(lines("ab", {.width = 50.0F, .height = 5.0F}), "ab") << "there always is one";
    EXPECT_EQ(lines("ab cd", {.width = 20.0F, .height = 5.0F}), "a\u2026*75");
    EXPECT_TRUE(text_.isCut());
    EXPECT_FLOAT_EQ(text_.height() * 20.0F, 18.0F);
}

TEST_F(TextTest, WhatAPlayerTypesStaysAsItIs) {
    EXPECT_EQ(lines("abcdefghij kl", {.width = 60.0F, .is_field = true}), "abcdef|ghij|kl");
}

TEST_F(TextTest, NothingIsLostAndNoLineIsTooWide) {
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    const auto number = [&](u32 end) { return random() % end; };
    for (int i = 0; i < 3'000; ++i) {
        std::string text;
        for (u32 k = 0; k < 60; ++k) {
            text += number(5) == 0 ? std::vector<std::string>{" ", "  ", "\n", "-", "\u00AD", "\u00A0"}[number(6)] : std::string(1 + number(4), 'a');
        }
        const Text::Room room{.width = as<f32>(20 + number(300)), .font_size = 20.0F};
        const auto all = lines(text, room);
        SCOPED_TRACE(fmt::format("\"{}\" with the width {}: {}", text, room.width, all));

        const auto size = text_.shrink() * room.font_size;
        u32 next = 0;
        for (const auto& line : text_.lines()) {
            ASSERT_LE(line.width * size, room.width + 0.02F);
            for (; next < line.begin; ++next) {  // Only these are left out between two lines.
                ASSERT_TRUE(letters_[next].code == ' ' || letters_[next].code == '\n' || letters_[next].code == 0xAD);
            }
            next = line.end;
        }
        ASSERT_GE(next + 2, letters_.size() - as<usize>(std::ranges::count(text, ' ')));
        // A smaller size is only taken when a piece needs it.
        ASSERT_EQ(text_.shrink() < 1.0F, text_.longestPiece() * 20.0F > room.width + 0.02F);
    }
}

TEST_F(TextTest, LongTextsAreNoProblem) {
    std::string text;
    while (text.size() < 100'000) {
        text += "Lorem ipsum dolor sit amet consetetur ";
    }
    lines(text, {.width = 500.0F});
    EXPECT_GT(text_.lines().size(), 1'900U);
    lines(std::string(100'000, 'x'), {.width = 500.0F});
    EXPECT_EQ(text_.lines().size(), 1'539U) << "with 75 % of the size 65 letters and a hyphen are in a line";
}

TEST_F(TextTest, Marks) {
    const ui::Marks marks{.color = [](std::string_view name) { return name == "red" ? std::optional{0xFF0000FFU} : std::nullopt; },
                          .key = [](std::string_view action) -> std::string { return action == "dash" ? "Space" : "?"; },
                          .image = [](std::string_view file) -> std::expected<u32, std::string> {
                              return file == "a.png" ? std::expected<u32, std::string>{7} : std::unexpected(fmt::format("there is no file {}", file));
                          }};
    // Letters as they are, *a* is bold, (a) is red, [ and ] are the frame of a key, # is a picture.
    const auto read = [&](std::string_view text) {
        const auto problem = ui::readMarks(text, marks, letters_);
        std::string all;
        for (const auto& letter : letters_) {
            const auto code = letter.kind == Letter::Kind::LETTER      ? toUtf8(std::u32string{letter.code})
                              : letter.kind == Letter::Kind::IMAGE     ? fmt::format("#{}", letter.image)
                              : letter.kind == Letter::Kind::KEY_BEGIN ? "["
                                                                       : "]";
            const auto bold = letter.bold ? "*" + code + "*" : code;
            all += letter.color ? "(" + bold + ")" : bold;
        }
        return all + (problem.empty() ? "" : " " + problem);
    };
    EXPECT_EQ(read("a<red>b<b>c</>d</>e"), "a(b)(*c*)(d)e");
    EXPECT_EQ(read("<a.png> 5"), "#7 5");
    EXPECT_EQ(read("press <key:dash>!"), "press [Space]!");
    EXPECT_EQ(read("a << b"), "a < b");
    EXPECT_EQ(read("a</>b"), "ab") << "there is nothing to end";
    EXPECT_EQ(read("<red>never ended"), read("<red>never ended</>"));
    EXPECT_EQ(read("a < b"), "a < b \"<\" begins a mark, for the sign itself write \"<<\"");
    EXPECT_EQ(read("a <blue>b"), "a <blue>b \"<blue>\" is no mark: a colour, b, a file, key: or /");
    EXPECT_EQ(read("<b.png>"), "<b.png> there is no file b.png");
    EXPECT_EQ(read("<"), "< \"<\" begins a mark, for the sign itself write \"<<\"");
    EXPECT_EQ(read("<>"), "<> \"<>\" is no mark: a colour, b, a file, key: or /");
    EXPECT_EQ(read("a\xFFz"), "a\uFFFDz") << "broken UTF-8";
    EXPECT_EQ(read("a\xE4\xB8"), "a\uFFFD");
}

TEST_F(TextTest, TheNameOfAKeyIsNeverBroken) {
    const ui::Marks marks{.color = nullptr, .key = [](std::string_view) -> std::string { return "Left Shift"; }, .image = nullptr};
    EXPECT_EQ(ui::readMarks("ab <key:run> cd", marks, letters_), "");
    text_.measure(letters_, fonts_, ui::Fonts::TEST_FONT, false);
    EXPECT_NEAR(text_.longestPiece() * 20.0F, 112.0F, 0.01F) << "ten letters, and 0.3 of the size at both sides";
    text_.breakLines({.width = 120.0F});
    EXPECT_EQ(text_.lines().size(), 3U);
}

TEST_F(TextTest, DotsDoNotCutTheNameOfAKey) {
    const ui::Marks marks{.color = nullptr, .key = [](std::string_view) { return "Left Shift"; }, .image = nullptr};
    EXPECT_EQ(ui::readMarks("ab <key:run> cd", marks, letters_), "");
    text_.measure(letters_, fonts_, ui::Fonts::TEST_FONT, false);
    text_.breakLines({.width = 60.0F, .max_lines = 1});
    EXPECT_EQ(shown(), "ab\u2026*75");
}
